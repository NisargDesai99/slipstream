#include <arpa/inet.h>
#include <session/replay_sync.h>
#include <slipstream/analytics/matching_engine.h>
#include <slipstream/analytics/vwap.h>
#include <slipstream/codec/decoder.h>
#include <transport/endpoint.h>
#include <transport/medium.h>
#include <transport/tcp.h>
#include <utils/spsc.h>

#include <atomic>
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

namespace slipstream {
class SlipstreamSession {
 public:
  // Validate and own the configuration; networking starts separately in Run().
  static std::expected<std::unique_ptr<SlipstreamSession>, std::string>
  CreateSlipstreamSession(const std::string_view symbol, const int max_qty,
                          const double participation_cap,
                          const std::uint64_t vwap_window_ms,
                          const double band_bps,
                          const transport::Medium transport_medium,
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

    return std::unique_ptr<SlipstreamSession>(new SlipstreamSession{
        symbol, max_qty, participation_cap, vwap_window_ms, band_bps,
        transport_medium, std::move(market_data_endpoint),
        std::move(order_entry_endpoint)});
  }

  std::expected<void, std::string> Run() {
    try {
      auto md_listener_result = transport::TcpListener::Listen(
          transport::Endpoint{"0.0.0.0", market_data_endpoint_.port()});
      if (!md_listener_result) {
        throw std::system_error(md_listener_result.error(), "MD listen");
      }

      auto oe_listener_result = transport::TcpListener::Listen(
          transport::Endpoint{"0.0.0.0", order_entry_endpoint_.port()});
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

      std::atomic<bool> stopping{false};
      std::exception_ptr md_error;
      std::exception_ptr oe_error;
      std::size_t md_count = 0;
      std::size_t oe_count = 0;

      const auto shutdown = [&] {
        stopping.store(true, std::memory_order_release);
        md.Shutdown();
        oe.Shutdown();
      };
      const auto join = [&] {
        if (th_market_data_in_.joinable()) {
          th_market_data_in_.join();
        }
        if (th_order_entry_in_.joinable()) {
          th_order_entry_in_.join();
        }
      };

      try {
        const auto run_id = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::system_clock::now().time_since_epoch())
                .count());
        const auto deadline =
            std::chrono::steady_clock::now() + session::kStartupTimeout;
        session::CoordinateStart(md_frames, oe_frames, run_id, deadline);

        const auto receive =
            [&](session::FramedConnection& frames, frame::MessageType allowed,
                utils::SPSC<Message>& queue, std::exception_ptr& error,
                std::size_t& count) {
              try {
                count = RunReceiveLoop(frames, allowed, queue);
              } catch (...) {
                if (!stopping.load()) error = std::current_exception();
              }
              // Either client completing ends the session, or maybe do a drain?
              shutdown();
            };
        th_market_data_in_ = std::thread([&, receive] {
          receive(md_frames, frame::MessageType::Quote, market_data_in_,
                  md_error, md_count);
        });
        th_order_entry_in_ = std::thread([&, receive] {
          receive(oe_frames, frame::MessageType::Trade, order_entry_in_,
                  oe_error, oe_count);
        });

        RunEngine();
        join();

        if (md_error) {
          std::rethrow_exception(md_error);
        }
        if (oe_error) {
          std::rethrow_exception(oe_error);
        }
      } catch (...) {
        shutdown();
        join();
        throw;
      }
      std::cout << "Replay connections closed; received " << md_count
                << " quotes and " << oe_count << " intents" << std::endl;
      return {};
    } catch (const std::exception& error) {
      return std::unexpected(error.what());
    }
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
  std::size_t RunReceiveLoop(session::FramedConnection& connection,
                             frame::MessageType allowed,
                             utils::SPSC<Message>& queue) {
    std::size_t count = 0;
    while (auto bytes = connection.Read()) {
      const auto type = static_cast<frame::MessageType>((*bytes)[2]);
      if (type != allowed && type != frame::MessageType::Heartbeat &&
          type != frame::MessageType::SessionControl) {
        throw std::runtime_error("Unexpected message on replay connection");
      }
      market_data::MarketDataMessage decoded;
      if (auto result = decoder::Decode(*bytes, decoded); !result) {
        throw std::runtime_error(
            std::string{decoder::to_string(result.error())});
      }
      if (type == allowed) ++count;
      if (const auto* control =
              std::get_if<market_data::SessionControl>(&decoded);
          control && control->state == market_data::SessionState::Close)
        break;
      const bool relevant = std::visit(
          [&](const auto& message) {
            if constexpr (requires { message.symbol; }) {
              Symbol wanted{};
              std::copy(symbol_.begin(), symbol_.end(), wanted.begin());
              return message.symbol == wanted;
            }
            return true;
          },
          decoded);
      if (relevant) queue.Push(Message{decoded});
    }
    return count;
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
    std::cout << "Running Engine" << std::endl;
    std::cout
        << std::format(
               "Symbol = {}\nMax Qty = {}\nParticipation cap = {}\nVWAP "
               "Window ms = {}\nBand bps = {}\nTransport Medium = "
               "{}\nMarket Data Endpoint = {}:{}\nOrder Entry Endpoint = {}:{}",
               symbol_, max_qty_, participation_cap_, vwap_window_ms_,
               band_bps_, transport::ToString(transport_medium_),
               market_data_endpoint_.host(), market_data_endpoint_.port(),
               order_entry_endpoint_.host(), order_entry_endpoint_.port())
        << std::endl;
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

  auto session_result = slipstream::SlipstreamSession::CreateSlipstreamSession(
      symbol, max_qty, participation_cap, vwap_window_ms, band_bps,
      transport_medium, market_data_endpoint, order_entry_endpoint);
  if (!session_result) {
    std::cerr << std::format("Error creating Slipstream session: {}",
                             session_result.error())
              << std::endl;
    return 1;
  }

  auto& session = *session_result.value();
  if (auto result = session.Run(); !result) {
    std::cerr << "Slipstream session failed: " << result.error() << '\n';
    return 1;
  }

  return 0;
}
