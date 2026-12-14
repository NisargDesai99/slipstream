#ifndef SLIPSTREAM_REPLAY_SENDER_H
#define SLIPSTREAM_REPLAY_SENDER_H

#include <replay/csv_wrapper.h>
#include <session/replay_sync.h>

#include <condition_variable>
#include <exception>
#include <iostream>
#include <limits>
#include <mutex>
#include <queue>
#include <thread>
#include <type_traits>

namespace slipstream::session {
// ReadBatch fills only this client's row type, while CsvWrapper's origin is
// taken from the entire file. The final batch is drained even after EOF.
template <typename Row, typename ReadBatch>
void SendReplay(replay::CsvWrapper& csv, transport::TcpConnection& connection,
                std::queue<Row>& pending, ReadBatch read_batch) {
  read_batch();
  FramedConnection channel{connection};
  const ReplayClock clock = AwaitStart(
      channel,
      synchronization::Ready{csv.FirstTimestampNs(), csv.DatasetHash()});

  std::mutex mutex;
  std::condition_variable changed;
  bool stopping = false;
  std::exception_ptr receive_error;
  // Also watches MD for a server disconnect during startup or a long gap.
  std::jthread receiver{[&] {
    try {
      while (auto bytes = channel.Read()) {
        const auto type = static_cast<frame::MessageType>((*bytes)[2]);
        if constexpr (std::is_same_v<Row, market_data::Trade>) {
          if (type == frame::MessageType::NewOrder ||
              type == frame::MessageType::ExecReport) {
            order_entry::OrderEntryMessage reply;
            if (!decoder::Decode(*bytes, reply)) {
              throw std::runtime_error("Invalid order-entry response");
            }
            std::visit(
                [](const auto& value) {
                  std::cout << "OE response: order_id="
                            << value.client_order_id;
                  if constexpr (std::is_same_v<std::decay_t<decltype(value)>,
                                               order_entry::NewOrder>) {
                    std::cout << " decision=" << static_cast<char>(value.status)
                              << " trade_id=" << value.trade_id;
                  } else {
                    std::cout << " exec_status="
                              << static_cast<unsigned>(value.status)
                              << " cumulative_qty=" << value.filled_qty
                              << " avg_px_ticks=" << value.avg_px << " reason="
                              << static_cast<unsigned>(value.reason_code);
                  }
                  std::cout << std::endl;
                },
                reply);
            continue;
          }
        }
        market_data::MarketDataMessage control;
        if (!decoder::Decode(*bytes, control) ||
            (type != frame::MessageType::Heartbeat &&
             type != frame::MessageType::SessionControl)) {
          throw std::runtime_error("Unexpected server message during replay");
        }
        if (const auto* heartbeat =
                std::get_if<market_data::Heartbeat>(&control)) {
          std::cout << *heartbeat << std::endl;
        }
        if (const auto* state =
                std::get_if<market_data::SessionControl>(&control);
            state && state->state == market_data::SessionState::Close) {
          break;
        }
      }
      std::lock_guard lock{mutex};
      if (!stopping && std::chrono::steady_clock::now() <
                           clock.Deadline(csv.FirstTimestampNs())) {
        receive_error = std::make_exception_ptr(
            std::runtime_error("Server closed before replay start"));
      }
      stopping = true;
    } catch (...) {
      std::lock_guard lock{mutex};
      if (!stopping) {
        receive_error = std::current_exception();
      }
      stopping = true;
    }
    connection.Shutdown();
    changed.notify_all();
  }};

  const auto finish = [&] {
    {
      std::lock_guard lock{mutex};
      stopping = true;
    }
    connection.Shutdown();
    changed.notify_all();
    receiver.join();
  };

  try {
    std::size_t sent = 0;
    TimestampNs previous = csv.FirstTimestampNs();
    // Even an empty leg waits for the shared start before completing.
    {
      std::unique_lock lock{mutex};
      changed.wait_until(lock, clock.Deadline(previous),
                         [&] { return stopping; });
    }
    while (!pending.empty() || !csv.IsExhausted()) {
      {
        std::lock_guard lock{mutex};
        if (stopping) {
          break;
        }
      }
      if (pending.empty()) {
        read_batch();
        continue;
      }
      const auto& row = pending.front();
      if (row.ts_ns < previous) {
        throw std::runtime_error("CSV timestamps decrease");
      }
      previous = row.ts_ns;
      // Announce a lower bound before sleeping, not an early quote/trade.
      channel.WriteFrame(
          synchronization::Progress{row.ts_ns},
          std::chrono::steady_clock::now() + std::chrono::seconds{5});
      constexpr auto body_size = std::is_same_v<Row, market_data::Quote>
                                     ? frame::kQuoteBodySize
                                     : frame::kTradeBodySize;
      std::array<std::byte, frame::kFrameHeaderSize + body_size> bytes{};
      if (!encoder::Encode(row, bytes)) {
        throw std::runtime_error("Cannot encode replay row");
      }
      {
        std::unique_lock lock{mutex};
        if (changed.wait_until(lock, clock.Deadline(row.ts_ns),
                               [&] { return stopping; })) {
          break;
        }
      }
      if (auto result =
              connection.SendAll(bytes, std::chrono::steady_clock::now() +
                                            std::chrono::seconds{5});
          !result) {
        std::lock_guard lock{mutex};
        if (stopping && !receive_error) {
          break;
        }
        throw std::system_error(result.error(), "Send replay row");
      }
      pending.pop();
      ++sent;
    }
    bool peer_stopped;
    {
      std::lock_guard lock{mutex};
      peer_stopped = stopping;
    }
    if (!peer_stopped) {
      channel.WriteFrame(
          synchronization::Progress{std::numeric_limits<TimestampNs>::max()},
          std::chrono::steady_clock::now() + std::chrono::seconds{5});
      // Signal EOF without discarding the final decisions/reports from OE.
      connection.ShutdownWrite();
      receiver.join();
    } else {
      finish();
    }
    if (receive_error) {
      std::rethrow_exception(receive_error);
    }
    std::cout << "Replay sent " << sent << " rows" << std::endl;
  } catch (...) {
    if (receiver.joinable()) {
      finish();
    }
    throw;
  }
}
}  // namespace slipstream::session
#endif
