#ifndef SLIPSTREAM_ORDER_ENTRY_SESSION_H
#define SLIPSTREAM_ORDER_ENTRY_SESSION_H

#include <replay/csv_wrapper.h>
#include <slipstream/market_data.h>
#include <transport/tcp.h>

#include <expected>
#include <queue>
#include <string>
#include <string_view>

namespace order_entry {
class OrderEntrySession {
 public:
  static std::expected<OrderEntrySession, std::string> CreateOrderEntrySession(
      std::string_view csv_path,
      const transport::Endpoint& order_entry_endpoint);

  std::expected<void, std::string> Run();

 private:
  static constexpr int kCsvBatchSize = 50;

  slipstream::replay::CsvWrapper csv_;
  transport::TcpConnection connection_;
  std::queue<slipstream::market_data::Trade> transport_queue_;

  OrderEntrySession(slipstream::replay::CsvWrapper csv,
                    transport::TcpConnection connection);
};

}  // namespace order_entry

#endif  // SLIPSTREAM_ORDER_ENTRY_SESSION_H
