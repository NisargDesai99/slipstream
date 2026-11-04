#include "session/market_data_session.h"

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
  // TODO: maybe these should come from slipstream server
  // get session start timestamp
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

void MarketDataSession::Run() {
  int batch_number = 0;
  while (!csv_.IsExhausted()) {
    std::cout << std::format("Reading batch #{}", batch_number) << std::endl;
    if (auto read_result = csv_.ReadQuotes(kCsvBatchSize, transport_queue_);
        !read_result) {
      std::cerr << "Failed to read more data from given CSV file" << std::endl;
      return;
    }

    // read items from queue and send based on time difference

    batch_number++;
  }
}

MarketDataSession::MarketDataSession(slipstream::replay::CsvWrapper csv,
                                     transport::TcpConnection connection)
    : csv_{std::move(csv)}, connection_{std::move(connection)} {}
}  // namespace market_data
