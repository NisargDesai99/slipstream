#include <arpa/inet.h>
#include <slipstream/analytics/vwap.h>
#include <slipstream/codec/decoder.h>
#include <slipstream/matching_engine.h>
#include <transport/endpoint.h>
#include <transport/medium.h>
#include <transport/tcp.h>
#include <utils/spsc.h>

#include <charconv>
#include <cmath>
#include <cxxopts.hpp>
#include <expected>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace slipstream::decoder {
template <typename T>
class Decoder {
 public:
 private:
};
}  // namespace slipstream::decoder

namespace slipstream {
class SlipstreamSession {
 public:
  // Validate and own the configuration; networking starts separately in Run().
  static std::expected<SlipstreamSession, std::string> CreateSlipstreamSession(
      const std::string_view symbol, const int max_qty,
      const double participation_cap, const std::uint64_t vwap_window_ms,
      const double band_bps, const transport::Medium transport_medium,
      transport::Endpoint market_data_endpoint,
      transport::Endpoint order_entry_endpoint) {
    if (symbol.empty() || symbol.size() > kSymbolSize ||
        symbol.find('\0') != std::string_view::npos) {
      return std::unexpected("symbol must contain 1 to 12 non-null characters");
    }
    if (max_qty <= 0) {
      return std::unexpected("max_qty must be positive");
    }
    if (!std::isfinite(participation_cap) || participation_cap < 0.0 ||
        participation_cap > 1.0) {
      return std::unexpected("participation_cap must be finite and in [0, 1]");
    }
    if (vwap_window_ms == 0) {
      return std::unexpected("vwap_window_ms must be positive");
    }
    if (band_bps < 0) {
      return std::unexpected("band_bps must be nonnegative");
    }

    return SlipstreamSession{symbol,
                             max_qty,
                             participation_cap,
                             vwap_window_ms,
                             band_bps,
                             transport_medium,
                             std::move(market_data_endpoint),
                             std::move(order_entry_endpoint)};
  }

  void Run() {
    // start loop for market data inputs
    auto market_data_listen_endpoint =
        transport::Endpoint{"0.0.0.0", market_data_endpoint_.port()};
    std::expected<transport::TcpListener, std::error_code>
        market_data_connection_result =
            transport::TcpListener::Listen(market_data_listen_endpoint);
    if (!market_data_connection_result) {
      const auto& error = market_data_connection_result.error();
      std::cerr << std::format(
                       "Error connecting to market data client\nAddress = "
                       "{}:{} - {} "
                       "[{}:{}]",
                       market_data_endpoint_.host(),
                       market_data_endpoint_.port(), error.message(),
                       error.category().name(), error.value())
                << std::endl;
      return;
    }

    auto order_entry_listen_endpoint =
        transport::Endpoint{"0.0.0.0", order_entry_endpoint_.port()};
    std::expected<transport::TcpListener, std::error_code>
        order_entry_connection_result =
            transport::TcpListener::Listen(order_entry_listen_endpoint);
    if (!order_entry_connection_result) {
      const auto& error = order_entry_connection_result.error();
      std::cerr << std::format(
                       "Error connecting to order entry client\nAddress = "
                       "{}:{} - {} "
                       "[{}:{}]",
                       order_entry_endpoint_.host(),
                       order_entry_endpoint_.port(), error.message(),
                       error.category().name(), error.value())
                << std::endl;
      return;
    }

    transport::TcpListener market_data_listener{
        std::move(market_data_connection_result.value())};
    transport::TcpListener order_entry_listener{
        std::move(order_entry_connection_result.value())};
    decoder::Decoder<Message> decoder{};
    th_market_data_in_ = std::thread([&, this] {
      std::cout << "Waiting for market data client connection" << std::endl;
      auto connection = market_data_listener.Accept();
      if (!connection) {
        std::cerr << "Error accepting market data connection: "
                  << connection.error().message() << '\n';
        return;
      }
      std::cout << "Connected to market data client" << std::endl;
      auto result =
          RunReceiveLoop(*connection, decoder, market_data_in_, symbol_);
      if (!result.has_value()) {
        std::cerr << "Error running market data receive loop: "
                  << result.error() << '\n';
      }
    });

    th_order_entry_in_ = std::thread([&, this] {
      std::cout << "Waiting for order entry client connection" << std::endl;
      auto connection = order_entry_listener.Accept();
      if (!connection) {
        std::cerr << "Error accepting order entry connection: "
                  << connection.error().message() << '\n';
        return;
      }
      std::cout << "Connected to order entry client" << std::endl;
      auto result =
          RunReceiveLoop(*connection, decoder, order_entry_in_, symbol_);
      if (!result.has_value()) {
        std::cerr << "Error running order entry receive loop: "
                  << result.error() << '\n';
      }
    });

    th_order_entry_out_ = std::thread{[&] { RunSendLoop(); }};
    th_engine_thread_ = std::thread([&] { RunEngine(); });

    // Keep the local listeners and decoder alive until their workers finish.
    th_market_data_in_.join();
    th_order_entry_in_.join();
    th_order_entry_out_.join();
    th_engine_thread_.join();
  }

 private:
  SlipstreamSession(const std::string_view symbol, const int max_qty,
                    const double participation_cap,
                    const std::uint64_t vwap_window_ms, const double band_bps,
                    const transport::Medium transport_medium,
                    transport::Endpoint market_data_endpoint,
                    transport::Endpoint order_entry_endpoint)
      : symbol_{symbol},
        max_qty_{max_qty},
        participation_cap_{participation_cap},
        vwap_window_ms_{vwap_window_ms},
        band_bps_{band_bps},
        transport_medium_{transport_medium},
        market_data_endpoint_{std::move(market_data_endpoint)},
        order_entry_endpoint_{std::move(order_entry_endpoint)},
        market_data_in_{utils::SPSC<Message>()},
        order_entry_in_{utils::SPSC<Message>()},
        order_entry_out_{utils::SPSC<Message>()} {}
  // TODO: need to make these queues stricter probably ^

  using Message = std::variant<market_data::MarketDataMessage,
                               order_entry::OrderEntryMessage>;
  std::expected<void, std::string> RunReceiveLoop(
      transport::TcpConnection& connection,
      const decoder::Decoder<Message>& decoder, utils::SPSC<Message>& queue,
      std::string trade_symbol) {
    std::cout << "Running receive loop" << std::endl;
    auto result = connection.Receive<Message>(
        queue, trade_symbol, [&](const Message& message) {
          // Handle message.
          std::cout << "Handling message" << std::endl;
          queue.Push(message);
        });
    if (!result) {
      return std::unexpected(result.error().message());
    }
    return {};
  }

  void RunSendLoop() {
    // initialize/ensure tcp connection
    std::cout << "Ran send loop" << std::endl;
  }

  void RunEngine() {
    // process incoming market data and order entry data
    // start:
    //  * matching engine
    //  * vwap generation
    //  * trade validation
    std::cout << "Ran Engine" << std::endl;
  }

  // instrument to trade
  std::string symbol_;

  // ceiling on any trade
  int max_qty_;

  // fraction in [0,1] range
  double participation_cap_;

  // length of the trailing rolling window in ms
  std::uint64_t vwap_window_ms_;

  // Required edge, in basis points, before you cross. One basis point is
  // 0.01%
  double band_bps_;

  transport::Medium transport_medium_;

  // Owned numeric IPv4 addresses and parsed ports for the server listeners.
  transport::Endpoint market_data_endpoint_;
  transport::Endpoint order_entry_endpoint_;

  // declare queues first
  utils::SPSC<Message> market_data_in_;
  utils::SPSC<Message> order_entry_in_;
  utils::SPSC<Message> order_entry_out_;

  // threads that will work on the queues above ^
  std::thread th_market_data_in_;
  std::thread th_order_entry_in_;
  std::thread th_order_entry_out_;
  std::thread th_engine_thread_;

  // VWAP implementation
  analytics::Vwap vwap_;

  MatchingEngine matching_engine_;
};
}  // namespace slipstream

std::expected<std::filesystem::path, std::string> ValidateFilePath(
    const std::string& path_str) {
  std::filesystem::path path{path_str};
  std::error_code error;
  const std::filesystem::file_status file_status =
      std::filesystem::status(path, error);

  if (error) {
    return std::unexpected("Unable to inspect path : " + error.message());
  }
  if (!std::filesystem::exists(file_status)) {
    return std::unexpected("Path does not exist");
  }
  if (!std::filesystem::is_regular_file(file_status)) {
    return std::unexpected("Path is not a regular file");
  }

  return path;
}

int main(int argc, char* argv[]) {
  std::cout << "Starting slipstream server\n";

  // validate args
  // get ip and port from args
  // --md-[host|port]
  // --oe-[host|port]
  cxxopts::Options options("Slipstream", "Main slipstream server");

  std::string symbol;
  int max_qty = 0;
  double participation_cap = 0.0;
  std::uint64_t vwap_window_ms = 0;
  double band_bps = 0.0;
  std::string transport_medium_str;
  transport::Endpoint market_data_endpoint{};
  transport::Endpoint order_entry_endpoint{};

  options.add_options()("symbol", "Symbol to trade",
                        cxxopts::value<std::string>(symbol))(
      "max-quantity", "Ceiling on any trade", cxxopts::value<int>(max_qty))(
      "participation-cap",
      "Fraction in [0,1]. Cumulative executed qty must stay ≤ cap × cumulative "
      "market volume observed since start.",
      cxxopts::value<double>(participation_cap))(
      "vwap-window-ms",
      "Length of the trailing rolling window used for the VWAP benchmark.",
      cxxopts::value<std::uint64_t>(vwap_window_ms))(
      "band-bps",
      "Required edge, in basis points, before you will cross. One basis point "
      "is 0.01%",
      cxxopts::value<double>(band_bps))(
      "transport", "tcp (required), grpc / udp-multicast (Milestone 4)",
      cxxopts::value<std::string>(transport_medium_str))(
      "md-host", "Market data client host",
      cxxopts::value<std::string>(market_data_endpoint.host()))(
      "md-port", "Market data client port",
      cxxopts::value<std::uint16_t>(market_data_endpoint.port()))(
      "oe-host", "Order entry client host",
      cxxopts::value<std::string>(order_entry_endpoint.host()))(
      "oe-port", "Order entry client port",
      cxxopts::value<std::uint16_t>(order_entry_endpoint.port()));

  auto result = options.parse(argc, argv);
  for (const auto& item : result) {
    std::cout << std::format("Received arg {}: {}", item.key(),
                             item.as<std::string>())
              << std::endl;
  }

  transport::Medium transport_medium =
      transport::ParseTransportMedium(transport_medium_str);

  // get session start timestamp
  const auto timestamp_ns = static_cast<slipstream::TimestampNs>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::floor<std::chrono::days>(
              std::chrono::system_clock::now())
              .time_since_epoch())
          .count());

  std::expected<slipstream::SlipstreamSession, std::string> session_result =
      slipstream::SlipstreamSession::CreateSlipstreamSession(
          symbol, max_qty, participation_cap, vwap_window_ms, band_bps,
          transport_medium, market_data_endpoint, order_entry_endpoint);
  if (!session_result.has_value()) {
    std::cerr << "Error creating Slipstream session" << std::endl;
    return 1;
  }

  slipstream::SlipstreamSession session = std::move(session_result.value());
  session.Run();

  return 0;
}
