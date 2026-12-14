#ifndef SLIPSTREAM_SESSION_H
#define SLIPSTREAM_SESSION_H

#include <session/replay_input.h>
#include <slipstream/execution_engine.h>
#include <transport/endpoint.h>
#include <transport/medium.h>
#include <transport/tcp.h>
#include <utils/spsc.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

namespace slipstream {

class SlipstreamSession {
 public:
  // Validate and own the configuration; networking starts separately in Run().
  static std::expected<std::unique_ptr<SlipstreamSession>, std::string>
  CreateSlipstreamSession(std::string_view symbol, int max_qty,
                          ExecutionThresholds thresholds,
                          std::uint64_t vwap_window_ms,
                          transport::Medium transport_medium,
                          transport::Endpoint market_data_endpoint,
                          transport::Endpoint order_entry_endpoint);

  std::expected<void, std::string> Run();

 private:
  using FeedMessage = market_data::MarketDataMessage;
  using ReplayInput = session::ReplayInput;

  SlipstreamSession(std::string_view symbol, int max_qty,
                    ExecutionThresholds thresholds,
                    std::uint64_t vwap_window_ms,
                    transport::Medium transport_medium,
                    transport::Endpoint market_data_endpoint,
                    transport::Endpoint order_entry_endpoint);

  void NotifyInputChange();
  bool PublishInput(utils::SPSC<ReplayInput>& queue,
                    const ReplayInput& message);
  void RunSendLoop(transport::TcpConnection& connection);
  void PublishReply(const order_entry::OrderEntryMessage& message);
  void ProcessEvent(const FeedMessage& message);
  void RunEngine();

  // instrument to trade
  std::string symbol_;

  // Assessment limits for each historical order.
  int max_qty_;
  ExecutionThresholds thresholds_;

  // length of the trailing rolling window in ms
  std::uint64_t vwap_window_ms_;

  transport::Medium transport_medium_;

  // Owned numeric IPv4 addresses and parsed ports for the server listeners.
  transport::Endpoint market_data_endpoint_;
  transport::Endpoint order_entry_endpoint_;

  std::atomic<std::uint64_t> input_changes_{0};
  std::atomic<bool> stopping_{false};
  std::atomic<bool> md_finished_{false};
  std::atomic<bool> oe_finished_{false};
  std::atomic<bool> engine_finished_{false};
  std::atomic<bool> output_aborted_{false};

  // declare queues first
  utils::SPSC<ReplayInput> market_data_in_;
  utils::SPSC<ReplayInput> order_entry_in_;
  utils::SPSC<order_entry::OrderEntryMessage> order_entry_out_;

  // Input reader threads belong to the transports; the session owns output.
  std::thread th_order_entry_out_;

  // Trading state is accessed only by the processing thread.
  std::unique_ptr<ExecutionEngine> execution_;
  std::size_t quotes_processed_ = 0;
  std::size_t market_trades_generated_ = 0;
  std::size_t intents_processed_ = 0;
};

}  // namespace slipstream

#endif  // SLIPSTREAM_SESSION_H
