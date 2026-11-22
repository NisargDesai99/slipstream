#ifndef SLIPSTREAM_MARKET_DATA_SESSION_H
#define SLIPSTREAM_MARKET_DATA_SESSION_H

#include <replay/csv_wrapper.h>
#include <slipstream/market_data.h>
#include <transport/tcp.h>

#include <expected>
#include <queue>
#include <string>
#include <string_view>

namespace market_data {
class MarketDataSession {
 public:
  static std::expected<MarketDataSession, std::string> CreateMarketDataSession(
      std::string_view csv_path,
      const transport::Endpoint& market_data_endpoint);

  std::expected<void, std::string> Run();

 private:
  static constexpr int kCsvBatchSize = 50;

  slipstream::replay::CsvWrapper csv_;
  transport::TcpConnection connection_;
  std::queue<slipstream::market_data::Quote> transport_queue_;

  MarketDataSession(slipstream::replay::CsvWrapper csv,
                    transport::TcpConnection connection);
};

}  // namespace market_data

#endif  // SLIPSTREAM_MARKET_DATA_SESSION_H
