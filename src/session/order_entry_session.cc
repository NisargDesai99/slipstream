#include "session/order_entry_session.h"

#include <slipstream/types.h>
#include <session/replay_sender.h>

#include <chrono>
#include <format>
#include <iostream>
#include <utility>

namespace order_entry {

std::expected<OrderEntrySession, std::string>
OrderEntrySession::CreateOrderEntrySession(
    const std::string_view csv_path,
    const transport::Endpoint& order_entry_endpoint) {
  // TODO: maybe these should come from slipstream server
  // get session start timestamp
  const auto last_midnight_ns = static_cast<slipstream::TimestampNs>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::floor<std::chrono::days>(
              std::chrono::system_clock::now())
              .time_since_epoch())
          .count());

  auto csv_result = slipstream::replay::CsvWrapper::CreateCsvWrapper(
      csv_path, last_midnight_ns);
  if (!csv_result) {
    return std::unexpected(std::format("Error setting up the CSV parser: {}\n",
                                       csv_result.error()));
  }

  auto connect_result = transport::TcpConnection::Connect(order_entry_endpoint);
  if (!connect_result) {
    return std::unexpected(std::format(
        "Error setting up the TCP connection to slipstream server: {}\n",
        connect_result.error().message()));
  }

  return OrderEntrySession{std::move(csv_result.value()),
                           std::move(connect_result.value())};
}

std::expected<void, std::string> OrderEntrySession::Run() {
  try {
    slipstream::session::SendReplay(csv_, connection_, transport_queue_, [&] {
      auto result = csv_.ReadTrades(kCsvBatchSize, transport_queue_);
      if (!result) throw std::runtime_error(result.error());
    });
    return {};
  } catch (const std::exception& error) {
    connection_.Shutdown();
    return std::unexpected(error.what());
  }
}

OrderEntrySession::OrderEntrySession(slipstream::replay::CsvWrapper csv,
                                     transport::TcpConnection connection)
    : csv_{std::move(csv)}, connection_{std::move(connection)} {}
}  // namespace order_entry
