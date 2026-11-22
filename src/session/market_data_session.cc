#include "session/market_data_session.h"

#include <session/replay_sender.h>
#include <slipstream/types.h>

#include <chrono>
#include <format>
#include <iostream>
#include <utility>

namespace market_data {

std::expected<MarketDataSession, std::string>
MarketDataSession::CreateMarketDataSession(
    const std::string_view csv_path,
    const transport::Endpoint& market_data_endpoint) {
  const auto timestamp_ns = static_cast<slipstream::TimestampNs>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::floor<std::chrono::days>(
              std::chrono::system_clock::now())
              .time_since_epoch())
          .count());

  auto csv_result =
      slipstream::replay::CsvWrapper::CreateCsvWrapper(csv_path, timestamp_ns);
  if (!csv_result) {
    std::cerr << "Error setting up the CSV parser: " << csv_result.error()
              << std::endl;
    return std::unexpected(
        std::format("Error setting up the CSV parser: {}", csv_result.error()));
  }

  auto connect_result = transport::TcpConnection::Connect(market_data_endpoint);
  if (!connect_result) {
    return std::unexpected(std::format(
        "Error setting up the TCP connection to slipstream server: {}\n",
        connect_result.error().message()));
  }

  return MarketDataSession{std::move(csv_result.value()),
                           std::move(connect_result.value())};
}

std::expected<void, std::string> MarketDataSession::Run() {
  try {
    slipstream::session::SendReplay(csv_, connection_, transport_queue_, [&] {
      auto result = csv_.ReadQuotes(kCsvBatchSize, transport_queue_);
      if (!result) throw std::runtime_error(result.error());
    });
    return {};
  } catch (const std::exception& error) {
    connection_.Shutdown();
    return std::unexpected(error.what());
  }
}

MarketDataSession::MarketDataSession(slipstream::replay::CsvWrapper csv,
                                     transport::TcpConnection connection)
    : csv_{std::move(csv)}, connection_{std::move(connection)} {}
}  // namespace market_data
