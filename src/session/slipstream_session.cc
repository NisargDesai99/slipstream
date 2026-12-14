#include <session/framed_connection.h>
#include <session/input_merger.h>
#include <session/replay_sync.h>
#include <session/slipstream_session.h>
#include <session/tcp_feed_transport.h>
#include <slipstream/codec/encoder.h>

#include <algorithm>
#include <chrono>
#include <exception>
#include <format>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace slipstream {

// Validate and own the configuration; networking starts separately in Run().
std::expected<std::unique_ptr<SlipstreamSession>, std::string>
SlipstreamSession::CreateSlipstreamSession(
    const std::string_view symbol, const int max_qty,
    const ExecutionThresholds thresholds, const std::uint64_t vwap_window_ms,
    const transport::Medium transport_medium,
    transport::Endpoint market_data_endpoint,
    transport::Endpoint order_entry_endpoint) {
  if (transport_medium != transport::Medium::TCP) {
    return std::unexpected("Only TCP transport is supported");
  }

  if (market_data_endpoint.host().empty() ||
      order_entry_endpoint.host().empty() || !market_data_endpoint.port() ||
      !order_entry_endpoint.port()) {
    return std::unexpected(
        "Both MD and OE require an IPv4 address and a nonzero port");
  }

  if (symbol.empty() || symbol.size() > kSymbolSize ||
      symbol.find('\0') != std::string_view::npos) {
    return std::unexpected("symbol must contain 1 to 12 non-null characters");
  }

  if (max_qty <= 0) {
    return std::unexpected("max_qty must be positive");
  }

  if (vwap_window_ms == 0 ||
      vwap_window_ms > std::numeric_limits<TimestampNs>::max() / 1'000'000) {
    return std::unexpected("vwap_window_ms must be positive");
  }

  return std::unique_ptr<SlipstreamSession>(new SlipstreamSession{
      symbol, max_qty, thresholds, vwap_window_ms, transport_medium,
      std::move(market_data_endpoint), std::move(order_entry_endpoint)});
}

std::expected<void, std::string> SlipstreamSession::Run() {
  try {
    auto md_listener_result =
        transport::TcpListener::Listen(market_data_endpoint_);
    if (!md_listener_result) {
      throw std::system_error(md_listener_result.error(), "MD listen");
    }

    auto oe_listener_result =
        transport::TcpListener::Listen(order_entry_endpoint_);
    if (!oe_listener_result) {
      throw std::system_error(oe_listener_result.error(), "OE listen");
    }

    std::cout << "Waiting for both replay clients" << std::endl;
    auto md_result = md_listener_result->Accept();
    if (!md_result) {
      throw std::system_error(md_result.error(), "MD accept");
    }

    auto oe_result = oe_listener_result->Accept();
    if (!oe_result) {
      throw std::system_error(oe_result.error(), "OE accept");
    }

    auto& md = *md_result;
    auto& oe = *oe_result;
    session::FramedConnection md_frames{md};
    session::FramedConnection oe_frames{oe};
    session::TcpFeedTransport md_feed{md, session::FeedRole::MarketData};
    session::TcpFeedTransport oe_feed{oe, session::FeedRole::OrderEntry};

    std::exception_ptr md_error;
    std::exception_ptr oe_error;
    std::exception_ptr writer_error;
    std::size_t md_count = 0;
    std::size_t oe_count = 0;

    const auto stop_inputs = [&] {
      // Release callbacks waiting on full queues before interrupting recv.
      stopping_.store(true, std::memory_order_release);
      NotifyInputChange();
      md_feed.Stop();
      oe_feed.Stop();
    };
    const auto shutdown = [&] {
      stop_inputs();
      output_aborted_.store(true, std::memory_order_release);
      NotifyInputChange();
      md.Shutdown();
      oe.Shutdown();
    };
    const auto join = [&] {
      md_feed.Join();
      oe_feed.Join();
      if (th_order_entry_out_.joinable()) {
        th_order_entry_out_.join();
      }
    };

    try {
      const auto run_id = static_cast<std::uint64_t>(
          std::chrono::duration_cast<std::chrono::nanoseconds>(
              std::chrono::system_clock::now().time_since_epoch())
              .count());
      const auto deadline =
          std::chrono::steady_clock::now() + session::kStartupTimeout;
      const auto start =
          session::CoordinateStart(md_frames, oe_frames, run_id, deadline);
      Symbol wanted{};
      std::ranges::copy(symbol_, wanted.begin());
      execution_ = std::make_unique<ExecutionEngine>(ExecutionConfig{
          wanted, start.first_csv_ts_ns, vwap_window_ms_ * 1'000'000,
          static_cast<Quantity>(max_qty_), thresholds_});
      th_order_entry_out_ = std::thread([&] {
        try {
          RunSendLoop(oe);
        } catch (...) {
          writer_error = std::current_exception();
          output_aborted_.store(true, std::memory_order_release);
          NotifyInputChange();
          stop_inputs();
        }
      });

      const auto receive_finished =
          [&](session::TcpFeedTransport::Completion completion,
              std::atomic<bool>& finished, std::exception_ptr& error,
              std::size_t& count) noexcept {
            count = completion.message_count;
            if (!stopping_.load(std::memory_order_acquire)) {
              error = completion.error;
            }

            // No further pushes are possible after publishing completion.
            finished.store(true, std::memory_order_release);
            NotifyInputChange();

            // Per the protocol, either client completing ends the session.
            // RunEngine still drains messages already accepted by the queues.
            stop_inputs();
          };

      md_feed.Start(
          [this](const ReplayInput& input) {
            return PublishInput(market_data_in_, input);
          },
          [&, receive_finished](
              session::TcpFeedTransport::Completion completion) noexcept {
            receive_finished(std::move(completion), md_finished_, md_error,
                             md_count);
          });
      oe_feed.Start(
          [this](const ReplayInput& input) {
            return PublishInput(order_entry_in_, input);
          },
          [&, receive_finished](
              session::TcpFeedTransport::Completion completion) noexcept {
            receive_finished(std::move(completion), oe_finished_, oe_error,
                             oe_count);
          });

      RunEngine();
      engine_finished_.store(true, std::memory_order_release);
      NotifyInputChange();
      join();
      md.Shutdown();
      oe.Shutdown();

      if (md_error) {
        std::rethrow_exception(md_error);
      }
      if (oe_error) {
        std::rethrow_exception(oe_error);
      }
      if (writer_error) {
        std::rethrow_exception(writer_error);
      }
    } catch (...) {
      shutdown();
      join();
      throw;
    }
    std::cout << "Replay connections closed; received " << md_count
              << " quotes and " << oe_count << " intents" << std::endl;
    std::cout << "Processed " << quotes_processed_ << " quotes; generated "
              << market_trades_generated_ << " market trades; processed "
              << intents_processed_ << " intents" << std::endl;
    execution_->Report(std::cout);
    return {};
  } catch (const std::exception& error) {
    return std::unexpected(error.what());
  }
}

SlipstreamSession::SlipstreamSession(const std::string_view symbol,
                                     const int max_qty,
                                     const ExecutionThresholds thresholds,
                                     const std::uint64_t vwap_window_ms,
                                     const transport::Medium transport_medium,
                                     transport::Endpoint market_data_endpoint,
                                     transport::Endpoint order_entry_endpoint)
    : symbol_{symbol},
      max_qty_{max_qty},
      thresholds_{thresholds},
      vwap_window_ms_{vwap_window_ms},
      transport_medium_{transport_medium},
      market_data_endpoint_{std::move(market_data_endpoint)},
      order_entry_endpoint_{std::move(order_entry_endpoint)} {}

void SlipstreamSession::NotifyInputChange() {
  input_changes_.fetch_add(1, std::memory_order_release);
  input_changes_.notify_all();
}

// Each queue retains exactly one producer and one consumer. Only the
// notification counter is shared by both readers and the processing thread.
bool SlipstreamSession::PublishInput(utils::SPSC<ReplayInput>& queue,
                                     const ReplayInput& message) {
  for (;;) {
    const auto observed = input_changes_.load(std::memory_order_acquire);
    if (stopping_.load(std::memory_order_acquire)) {
      return false;
    }
    if (queue.Push(message)) {
      NotifyInputChange();
      return true;
    }
    // Full queue: wait for a pop or shutdown, without dropping the message.
    input_changes_.wait(observed, std::memory_order_acquire);
  }
}

void SlipstreamSession::RunSendLoop(transport::TcpConnection& connection) {
  for (;;) {
    const auto observed = input_changes_.load(std::memory_order_acquire);
    if (output_aborted_.load(std::memory_order_acquire)) {
      return;
    }
    const bool finished = engine_finished_.load(std::memory_order_acquire);
    if (auto message = order_entry_out_.Pop()) {
      NotifyInputChange();
      const auto body = std::holds_alternative<order_entry::NewOrder>(*message)
                            ? frame::kNewOrderBodySize
                            : frame::kExecReportBodySize;
      std::vector<std::byte> bytes(frame::kFrameHeaderSize + body);
      if (!encoder::Encode(*message, bytes)) {
        throw std::runtime_error("Cannot encode OE response");
      }
      if (auto sent =
              connection.SendAll(bytes, std::chrono::steady_clock::now() +
                                            std::chrono::seconds{5});
          !sent) {
        throw std::system_error(sent.error(), "Send OE response");
      }
      continue;
    }
    if (finished) {
      return;
    }
    input_changes_.wait(observed, std::memory_order_acquire);
  }
}

void SlipstreamSession::PublishReply(
    const order_entry::OrderEntryMessage& message) {
  for (;;) {
    const auto observed = input_changes_.load(std::memory_order_acquire);
    if (output_aborted_.load(std::memory_order_acquire)) {
      throw std::runtime_error("OE writer stopped");
    }
    if (order_entry_out_.Push(message)) {
      NotifyInputChange();
      return;
    }
    input_changes_.wait(observed, std::memory_order_acquire);
  }
}

void SlipstreamSession::ProcessEvent(const FeedMessage& message) {
  const bool relevant = std::visit(
      [&](const auto& item) {
        if constexpr (requires { item.symbol; }) {
          Symbol wanted{};
          std::ranges::copy(symbol_, wanted.begin());
          return item.symbol == wanted;
        }
        return true;
      },
      message);
  if (relevant && std::holds_alternative<market_data::Quote>(message)) {
    ++quotes_processed_;
  }
  if (relevant && std::holds_alternative<market_data::Trade>(message)) {
    ++intents_processed_;
  }
  const auto events = execution_->Process(message);
  for (const auto& trade : events.market_trades) {
    ++market_trades_generated_;
    std::cout << "Market trade: price_ticks=" << trade.px
              << " qty=" << trade.qty << " timestamp_ns=" << trade.ts_ns
              << std::endl;
  }
  for (const auto& fill : events.fills) {
    std::cout << "Own fill: order_id=" << fill.order_id
              << " price_ticks=" << fill.px << " qty=" << fill.qty
              << " cumulative_qty=" << fill.cumulative_qty << std::endl;
  }
  for (const auto& reply : events.replies) {
    PublishReply(reply);
  }
  if (const auto* heartbeat = std::get_if<market_data::Heartbeat>(&message)) {
    std::cout << *heartbeat << std::endl;
  }
  if (const auto* control =
          std::get_if<market_data::SessionControl>(&message)) {
    std::cout << *control << std::endl;
  }
}

void SlipstreamSession::RunEngine() {
  std::cout << "Running Engine" << std::endl;
  std::cout
      << std::format(
             "Symbol = {}\nMax Qty = {}\nParticipation cap = {}\nVWAP "
             "Window ms = {}\nBand bps = {}\nTransport Medium = "
             "{}\nMarket Data Endpoint = {}:{}\nOrder Entry Endpoint = {}:{}",
             symbol_, max_qty_, thresholds_.ParticipationText(),
             vwap_window_ms_, thresholds_.BandBpsText(),
             transport::ToString(transport_medium_),
             market_data_endpoint_.host(), market_data_endpoint_.port(),
             order_entry_endpoint_.host(), order_entry_endpoint_.port())
      << std::endl;

  session::InputMerger merger;
  for (;;) {
    // Snapshot before checking queues: a concurrent notification then either
    // prevents sleeping or wakes us. Completion must be read before Pop().
    const auto observed = input_changes_.load(std::memory_order_acquire);
    const bool md_finished = md_finished_.load(std::memory_order_acquire);
    const bool oe_finished = oe_finished_.load(std::memory_order_acquire);
    bool progressed = false;

    const auto read = [&](std::size_t stream, auto& queue, bool finished) {
      if (merger.HasHead(stream)) {
        return;
      }
      if (auto input = queue.Pop()) {
        NotifyInputChange();
        merger.Push(stream, std::move(*input));
        progressed = true;
      } else if (finished) {
        merger.Finish(stream);
      }
    };

    read(0, market_data_in_, md_finished);
    read(1, order_entry_in_, oe_finished);

    if (auto message = merger.Next()) {
      ProcessEvent(*message);
      continue;
    }

    if (merger.Done()) {
      return;
    }

    if (progressed) {
      continue;
    }

    input_changes_.wait(observed, std::memory_order_acquire);
  }
}

}  // namespace slipstream
