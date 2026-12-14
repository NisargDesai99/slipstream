#include <session/slipstream_session.h>
#include <slipstream/execution_thresholds.h>
#include <transport/endpoint.h>
#include <transport/medium.h>

#include <cstdint>
#include <cxxopts.hpp>
#include <exception>
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
  cxxopts::Options options(argv[0], "Slipstream TCP replay server");

  std::string symbol;
  int max_qty = 0;
  std::string participation_cap = "0";
  std::uint64_t vwap_window_ms = 0;
  std::string band_bps = "0";
  std::string transport_medium_str;
  transport::Endpoint market_data_endpoint{};
  transport::Endpoint order_entry_endpoint{};

  options.add_options()("symbol", "Symbol to trade",
                        cxxopts::value<std::string>(symbol))(
      "max-quantity", "Maximum assessed order quantity",
      cxxopts::value<int>(max_qty))(
      "participation-cap",
      "Cumulative participation assessment limit in [0,1] (9 decimal places).",
      cxxopts::value<std::string>(participation_cap))(
      "vwap-window-ms",
      "Length of the trailing rolling window used for the VWAP benchmark.",
      cxxopts::value<std::uint64_t>(vwap_window_ms))(
      "band-bps",
      "Required improvement over arrival VWAP in basis points (6 decimal "
      "places).",
      cxxopts::value<std::string>(band_bps))(
      "transport", "Replay transport (tcp)",
      cxxopts::value<std::string>(transport_medium_str))(
      "md-host", "Local IPv4 address for market data",
      cxxopts::value<std::string>(market_data_endpoint.host()))(
      "md-port", "Market data listen port (1-65535)",
      cxxopts::value<std::uint16_t>(market_data_endpoint.port()))(
      "oe-host", "Local IPv4 address for order entry",
      cxxopts::value<std::string>(order_entry_endpoint.host()))(
      "oe-port", "Order entry listen port (1-65535)",
      cxxopts::value<std::uint16_t>(order_entry_endpoint.port()))("h,help",
                                                                  "Show usage");

  transport::Medium transport_medium;
  try {
    const auto args = options.parse(argc, argv);
    if (args.count("help")) {
      std::cout << options.help() << '\n';
      return 0;
    }
    transport_medium = transport::ParseTransportMedium(transport_medium_str);
  } catch (const std::exception& error) {
    std::cerr << "Error parsing arguments: " << error.what() << '\n'
              << options.help() << '\n';
    return 1;
  }

  const auto thresholds =
      slipstream::ExecutionThresholds::Parse(participation_cap, band_bps);
  if (!thresholds) {
    std::cerr << thresholds.error() << '\n';
    return 1;
  }

  auto session_result = slipstream::SlipstreamSession::CreateSlipstreamSession(
      symbol, max_qty, *thresholds, vwap_window_ms, transport_medium,
      market_data_endpoint, order_entry_endpoint);
  if (!session_result) {
    std::cerr << "Error creating Slipstream session: " << session_result.error()
              << '\n';
    return 1;
  }

  auto& session = *session_result.value();
  if (auto result = session.Run(); !result) {
    std::cerr << "Slipstream session failed: " << result.error() << '\n';
    return 1;
  }

  return 0;
}
