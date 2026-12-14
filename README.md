# Slipstream

C++23 replay server and MD/OE clients, using blocking TCP sockets and one reader
per connection. The processing thread owns the book, order state, and analytics;
a separate blocking OE writer sends decisions and cumulative execution reports.

## Build and verify

Use CMake 3.25 or newer, Git, and a C++23 toolchain with `std::expected` and
`std::format`. The first configure fetches the CSV parser, cxxopts, and GoogleTest.

```sh
cmake -S . -B cmake-build-debug -DCMAKE_BUILD_TYPE=Debug
cmake --build cmake-build-debug -j 4
ctest --test-dir cmake-build-debug --output-on-failure
```

The C++ integration tests open localhost sockets and launch the real server and
clients. There is no Python test dependency and no poll/epoll transport.

## Run a local replay

From the repository root, start the server in one terminal.

```sh
cmake-build-debug/apps/slipstream --symbol SYNTH1 --max-quantity 500 \
  --participation-cap 0.15 --vwap-window-ms 30000 --band-bps 5.5 \
  --md-host 127.0.0.1 --md-port 14200 --oe-host 127.0.0.1 --oe-port 14300 \
  --transport tcp
```

Run each client in a separate terminal with the same CSV file.

```sh
cmake-build-debug/apps/market_data_client --csv data/QandT.csv --host 127.0.0.1 --port 14200
```

```sh
cmake-build-debug/apps/order_entry_client --csv data/QandT.csv --host 127.0.0.1 --port 14300
```

The server binds the specified local IPv4 addresses. TCP is the only supported
transport. Both clients wait for the shared start and preserve the time gaps
in the input. The OE client prints decisions and fills, and the server prints
the execution report when either feed finishes.

## Server structure

- `apps/slipstream_main.cc` parses command-line configuration, creates a
  `SlipstreamSession`, and runs it.
- `include/session/slipstream_session.h` and `src/session/slipstream_session.cc`
  contain the server session: startup synchronization, SPSC queues, chronological
  input merging, the execution engine, the OE writer, and shutdown coordination.
- `include/session/tcp_feed_transport.h` and `src/session/tcp_feed_transport.cc`
  implement the concrete `TcpFeedTransport`. Each instance borrows one connection
  and owns one blocking reader thread. It reuses `FramedConnection` and the codec
  functions to validate and decode frames, then invokes a message callback on
  that reader thread. The session's callback publishes into its input queue and
  waits for space when necessary. `ReplayInput` is defined separately in
  `include/session/replay_input.h` for readers and the merger to share.

The session completes both clients' startup handshake before starting feed
readers. A transport invokes its completion callback once when reading ends,
whether through EOF, CLOSE, cancellation, or an error. The callback includes the
decoded message count and any exception. `Stop()` interrupts
receiving without joining or closing the write side; `Join()` waits for the
reader to exit. The session releases callbacks waiting on full queues before
stopping readers, and drains final OE replies before closing connections.
Connections and callback state remain alive until their readers have joined.

## Replay model

The server builds a simulated multi-level order book from two input streams:
Q rows on the MD connection replace external size at the specified bid/ask levels,
preserving other levels. Every structurally valid, nonduplicate T row on the OE
connection enters the simulation as a limit order, independent of its strategy
assessment. It may fill immediately, partially, or remain resting. A strategy
fill is the quantity actually matched against external liquidity, at its
execution price and time. The original T row is not itself a simulated execution.

- Both quote sides are replaced before matching. Zero removes external liquidity.
- External levels live in `OrderBook`; our resting orders live in
  `MatchingEngine::orders()`. A quote never replaces our remaining quantity.
- Best eligible prices execute first, with sequence priority at equal prices.
  Replacement gives external liquidity new priority; bid gets the first sequence
  within a Q. Execution uses the older participant's price. Our orders cannot
  match one another. HALT suspends own fills without removing resting orders.
- Rolling and session VWAP include external/external executions and actual
  strategy fills. Each execution contributes its price times filled quantity
  and its quantity exactly once, at its execution timestamp. Incoming intents
  and unfilled quantities contribute nothing. Strategy fills remain separate
  execution events for order tracking and consume liquidity from the book.
- Completed order records are retained for cumulative quantity and average-price
  reporting. This baseline favors clarity over high-throughput data structures.

## Ordering and protocol

The input merger preserves per-stream order and processes all MD events before
OE events at the same timestamp. Original CSV order within one stream is retained;
original cross-stream same-timestamp row order is not reconstructed.

In addition to startup types 20/21/22, both clients send `ReplayProgress` (type 23,
8-byte uint64 little-endian body). It promises that every subsequent feed event
has timestamp >= `next_ts_ns`. Clients announce their next row's timestamp before
waiting to send that row at its wall-time deadline. This allows the other stream
to advance during sparse periods without guessing from network arrival times.
UINT64_MAX is reserved for end-of-data. Decreasing progress, timestamps, or events
below an announced bound fail the session. Heartbeats are not progress promises.
Rebuild all three executables together when using this extension.

Either client EOF/CLOSE stops both input readers. The engine merges and drains
already-queued events; bytes not yet accepted by input
queues may be excluded at shutdown. Output is drained with bounded blocking sends.
Clients half-close their sending side at EOF and continue receiving final replies.
A disconnected/unresponsive OE receiver causes an explicit send failure, not an
unbounded output backlog. Processing errors abort instead of continuing a bad book.

## Assessment and execution rules

- Warm-up requires one full configured window from the shared CSV origin **and**
  ten quotes for the configured symbol. This gates decisions and outbound order
  replies, not simulated execution: valid orders can rest and fill during
  warm-up and their fills immediately contribute to VWAP.
- At each ordered T event, advance VWAP to its timestamp, then capture VWAP,
  the opposing external price, executed-plus-resting-plus-new quantity, and
  external market volume before submitting the order. After warm-up, evaluate
  these arrival snapshots immediately; earlier snapshots wait until the gate
  opens. Later prices, volume, fills, or benchmark expiration do not change the
  recorded assessment inputs. An early snapshot may cover less than one window.
- Each assessment produces `NewOrder` with A or R. Rejection is an informational
  strategy judgment, not removal from the book. Maximum quantity, band, and
  participation checks do not prevent structurally valid orders from executing.
  Zero quantity, invalid side, and duplicate IDs do prevent book entry.
- Maximum quantity assesses the entire intended order, not separately each fill.
- The band assesses the arrival snapshot: BUY requires
  `best_external_ask <= VWAP * (1 - band_bps/10000)`; SELL requires
  `best_external_bid >= VWAP * (1 + band_bps/10000)`.
  The snapshot keeps rolling notional and quantity separately. Both comparisons
  use integer cross-products and include equality, even for a fractional VWAP.
  No-volume/nonpositive arrival VWAP gives an explicit missing-benchmark
  rejection; a later VWAP is never substituted. All valid orders match according
  to their limit prices and priority, subject to session controls, with no band
  recheck at execution. Every fill updates VWAP before subsequent snapshots and
  slippage measurements, even when its order was assessed as rejected.
- Participation assessment is **cumulative across the session**. It checks
  executed strategy quantity + reserved open strategy quantity + new quantity
  <= cap * cumulative external/external execution quantity, using arrival-time
  totals. Resting quantity includes all simulated orders, regardless of their
  assessments. The simulation can exceed both quantity and participation limits;
  these limits judge the trading history rather than block its execution.
  Integer cross-products avoid division at the boundary. A fill moves quantity from
  reserved to executed, leaving the total committed quantity unchanged.
  Including strategy fills in VWAP does not add them to this external-volume
  participation denominator.
- VWAP retains trades in [t-window, t], evicting those strictly older than the
  cutoff. It advances on each ordered feed event and uses
  a deque with amortized O(1) eviction and signed 128-bit price-times-quantity sums.
  Both external/external executions and strategy fills enter and expire from
  the rolling window by their execution timestamps. Session VWAP uses all such
  executions since session start, without window expiration.
- Supply `--participation-cap` and `--band-bps` as plain nonnegative decimals,
  for example `0.15` and `5.5`. The cap must be in [0, 1] and is stored in
  billionths. The band is stored in millionths of a basis point, with room
  for the sell multiplier (maximum 18446744063709.551615 bps). Extra trailing
  zeros are allowed. Values requiring rounding and scientific notation are
  rejected at startup.
- `include/utils/int128.h` implements checked signed `Int128` with two 64-bit
  words. Notionals, exact average-fill division, participation cross-products,
  and combined session volume use this type without compiler 128-bit types.
  Multiplication/division support a 64-bit unsigned right operand (quantities
  and cap factors); this is not a complete general-purpose integer library.
  Overflow and invalid narrowing throw `std::overflow_error`; division by zero
  throws `std::domain_error`. Signed division truncates toward zero. For band
  checks, `CompareProducts` compares the full three-word magnitudes without
  narrowing the scaled products to 128 bits. Slippage accumulation and report
  formatting still use `long double`. C++ tests cover
  boundaries and compare randomized arithmetic against compiler-wide integers
  where available; those compiler types are used only in tests.
- HALT/OPEN feed controls suspend/resume decisions and own fills while external
  matching and VWAP continue. Valid T rows arriving during HALT enter the book
  and retain arrival snapshots, but wait to fill and receive replies until OPEN.
  CLOSE ends input. Console-driven control messages,
  the five-second staleness service, latency percentiles, and optional client
  timeout reconciliation are not currently implemented.
- NewOrder is server-to-OE, assessment status A/R. Each order's NewOrder precedes
  its execution reports. ExecReport status 0=ACK acknowledges simulation entry,
  even after NewOrder R; 1=FILL and 2=PARTIAL report actual executions. Status
  3=REJECT is reserved for invalid/duplicate input that never enters the book.
  ACK carries the assessment reason: 0=passed, 2=band/liquidity, 3=maximum quantity,
  4=participation, 5=missing/nonpositive arrival VWAP. Invalid-input REJECT uses
  reason 1 for invalid side/duplicate ID or 3 for zero quantity. Checks report
  the first failure in structural, quantity, benchmark, price, participation order.
- Reports for an unassessed order are buffered until its NewOrder is emitted.
  NewOrder uses the decision event timestamp; ACK uses the original T timestamp;
  buffered fills retain their actual execution timestamps and cumulative
  quantities. Delivery timestamps therefore need not be monotonic. If replay
  ends before assessment, the summary retains the pending assessment count and
  actual fills, but no premature decisions or buffered reports are emitted.
  Pending snapshots/reports use dynamic storage; memory grows with unresolved
  assessments and their partial fills during warm-up or HALT.
  The NewOrder body is **50 bytes**, excluding the frame header. Average fill
  prices are truncated to integer fixed-point ticks.
- CSV `ID` values are preserved if the column exists. Otherwise the OE client
  generates stable increasing IDs across batches. Duplicate trade IDs are rejected.

The exit report contains external market/executed strategy/resting strategy
volume, deferred assessments,
accepted/rejected assessment counts, average fill price, rolling and session VWAP,
actual participation, and quantity-weighted signed slippage against the benchmark
at each fill. Only fills with a positive pre-fill VWAP enter the slippage average;
fills without one still enter execution totals and VWAP. Negative slippage is
favorable for either side. Empty metrics print N/A. Resting orders cease with the
session; there is no persistence/reconnect replay.
