#ifndef SLIPSTREAM_REPLAY_CSV_READER_H
#define SLIPSTREAM_REPLAY_CSV_READER_H

#include <slipstream/market_data.h>

#include <csv.hpp>
#include <expected>
#include <filesystem>
#include <memory>
#include <string>

// TODO: standardize error codes

namespace slipstream::replay {
class CsvWrapper {
 public:
  static std::expected<std::unique_ptr<CsvWrapper>, std::string>
  CreateCsvWrapper(std::string_view path, TimestampNs session_midnight_time_ns);

  std::expected<std::size_t, std::string> ReadQuotes(
      std::size_t num_quotes, std::vector<market_data::Quote>& out) const;

  std::expected<std::size_t, std::string> ReadTrades(
      std::size_t num_trades, std::vector<market_data::Trade>& out) const;

 private:
  std::filesystem::path filepath_;
  std::unique_ptr<csv::CSVReader> reader_;

  // needed to calculate timestamp in nanoseconds for our given CSV timestamps
  // since those only give HH:MM:SS.mmm
  const TimestampNs session_midnight_time_ns_;

  CsvWrapper(const std::filesystem::path& path,
             std::unique_ptr<csv::CSVReader> reader,
             TimestampNs session_midnight_time_ns);
};
}  // namespace slipstream::replay

#endif  // SLIPSTREAM_REPLAY_CSV_READER_H
