#ifndef SLIPSTREAM_REPLAY_CSV_READER_H
#define SLIPSTREAM_REPLAY_CSV_READER_H

#include <slipstream/market_data.h>

#include <cstddef>
#include <cstdint>
#include <csv.hpp>
#include <expected>
#include <filesystem>
#include <queue>
#include <string>
#include <string_view>

namespace slipstream::replay {
class CsvWrapper {
 public:
  static std::expected<CsvWrapper, std::string> CreateCsvWrapper(
      std::string_view path, TimestampNs session_midnight_time_ns);

  std::expected<std::size_t, std::string> ReadQuotes(
      std::size_t num_quotes, std::queue<market_data::Quote>& out);

  std::expected<std::size_t, std::string> ReadTrades(
      std::size_t num_trades, std::queue<market_data::Trade>& out);

  [[nodiscard]] bool IsExhausted() const noexcept { return exhausted_; }

  [[nodiscard]] TimestampNs FirstTimestampNs() const {
    return first_timestamp_ns_;
  }

  [[nodiscard]] std::uint64_t DatasetHash() const { return dataset_hash_; }

 private:
  const std::filesystem::path filepath_;
  csv::CSVReader reader_;
  bool exhausted_ = false;
  TimestampNs first_timestamp_ns_ = 0;
  std::uint64_t dataset_hash_ = 0;
  std::int64_t trade_sequence_ = 0;

  // needed to calculate timestamp in nanoseconds for our given CSV timestamps
  // since those only give HH:MM:SS.mmm
  const TimestampNs session_midnight_time_ns_;

  CsvWrapper(std::filesystem::path path, csv::CSVReader reader,
             TimestampNs session_midnight_time_ns);
};
}  // namespace slipstream::replay

#endif  // SLIPSTREAM_REPLAY_CSV_READER_H
