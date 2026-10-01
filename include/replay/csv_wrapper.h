//
// Created by Nisarg Desai on 9/29/26.
//

#ifndef SLIPSTREAM_REPLAY_CSV_READER_H
#define SLIPSTREAM_REPLAY_CSV_READER_H

#include <slipstream/wire/market_data.h>

#include <csv.hpp>
#include <expected>
#include <filesystem>
#include <format>
#include <memory>
#include <string>

// TODO: standardize error codes

namespace slipstream::replay {
class CsvWrapper {
 public:
  static std::expected<std::unique_ptr<CsvWrapper>, std::string>
  CreateCsvWrapper(std::string_view path);

  std::expected<std::size_t, std::string> ReadQuotes(
      std::size_t num_quotes, std::vector<market_data::Quote>& out);

  std::expected<std::size_t, std::string> ReadTrades(
      std::size_t num_trades, std::vector<market_data::Trade>& out);

 private:
  std::filesystem::path filepath_;
  std::unique_ptr<csv::CSVReader> reader_;

  CsvWrapper(const std::filesystem::path& path,
             std::unique_ptr<csv::CSVReader> reader);
};
}  // namespace slipstream::replay

#endif  // SLIPSTREAM_REPLAY_CSV_READER_H
