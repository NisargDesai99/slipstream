#include <replay/csv_wrapper.h>
#include <slipstream/market_data.h>
#include <slipstream/types.h>

#include <chrono>
#include <expected>
#include <format>
#include <memory>
#include <string>

namespace slipstream::replay {
std::expected<TimestampNs, std::string> ParseTimestamp(
    std::string_view timestamp) {
  const auto now = std::chrono::system_clock::now();
  const auto today = std::chrono::floor<std::chrono::days>(now);
  std::istringstream ts_stream((timestamp.data()));
  int hours;
  int minutes;
  double seconds;
  char colon;
  if (ts_stream >> hours >> colon >> minutes >> colon >> seconds) {
    const auto total_ns = std::chrono::hours(hours) +
                          std::chrono::minutes(minutes) +
                          std::chrono::duration_cast<std::chrono::nanoseconds>(
                              std::chrono::duration<double>(seconds));
    const auto final_tp = today + total_ns;
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            final_tp.time_since_epoch())
            .count());
  }
  return std::unexpected(std::string{"Invalid timestamp encountered"});
}

// TODO: need to pad correctly still I think, dont think cases with diff number
// of decimal places is handled properly
std::expected<Price, std::string> ParsePrice(std::string_view text,
                                             std::string_view column) {
  std::string normalized{text};
  const std::size_t decimal = normalized.find('.');
  if (decimal != std::string_view::npos) {
    if (normalized.find('.', decimal + 1) != std::string_view::npos) {
      return std::unexpected(std::format(
          "Invalid {} value '{}': multiple decimal points", column, text));
    }

    normalized.erase(decimal, 1);
  }

  if (normalized.empty()) {
    return std::unexpected(std::format("Invalid {} value '{}'", column, text));
  }

  Price value{};
  const char* first = normalized.data();
  const char* last = normalized.data() + normalized.size();

  const auto [ptr, error] = std::from_chars(first, last, value);
  if (error == std::errc::result_out_of_range) {
    return std::unexpected(
        std::format("{} value is out of range: '{}'", column, text));
  }

  if (error != std::errc{} || ptr != last) {
    return std::unexpected(std::format("Invalid {} value '{}'", column, text));
  }

  return value;
}

CsvWrapper::CsvWrapper(const std::filesystem::path& path,
                       std::unique_ptr<csv::CSVReader> reader)
    : filepath_(path), reader_(std::move(reader)) {}

std::expected<std::unique_ptr<CsvWrapper>, std::string>
CsvWrapper::CreateCsvWrapper(std::string_view path) {
  csv::CSVFormat format;
  format.delimiter(',')
      .header_row(20)
      .variable_columns(csv::VariableColumnPolicy::THROW)
      .threading(false);
  try {
    auto reader = std::make_unique<csv::CSVReader>(path, format);
    return std::unique_ptr<CsvWrapper>(new CsvWrapper(path, std::move(reader)));
  } catch (const std::exception& e) {
    return std::unexpected(std::format("Failed to parse CSV: {}", e.what()));
  }
}

std::expected<std::size_t, std::string> CsvWrapper::ReadQuotes(
    std::size_t num_quotes, std::vector<market_data::Quote>& out) const {
  out.clear();
  out.reserve(num_quotes);

  try {
    csv::CSVRow row;
    // reader_->read_row() can throw
    while (out.size() < num_quotes && reader_->read_row(row)) {
      // Market-data client sends only quote rows.
      if (row["Type"].get_sv() != "Q") {
        continue;
      }

      // TODO: useful to debug correctness of parsing
      // std::cout << "symbol=" << row["Symbol"].get_sv()
      //           << " | timestamp=" << row["Timestamp"].get_sv()
      //           << " | bid_qty=" << row["BidQty"].get_sv()
      //           << " | bid_px=" << row["BidPrice"].get_sv()
      //           << " | ask_qty=" << row["AskQty"].get_sv()
      //           << " | ask_px=" << row["AskPrice"].get_sv() << '\n';

      std::string tmp_px_str;
      const std::string_view symbol_sv = row["Symbol"].get_sv();
      if (symbol_sv.empty() || symbol_sv.size() > kSymbolSize) {
        return std::unexpected("Invalid or malformed symbol encountered.");
      }

      Symbol symbol{};
      std::ranges::copy(symbol_sv, symbol.begin());

      std::expected<std::uint64_t, std::string> ts_ns =
          ParseTimestamp(row["Timestamp"].get_sv());
      if (!ts_ns) {
        return std::unexpected(ts_ns.error());
      }

      std::uint32_t bid_qty;
      if (!row["BidQty"].try_get(bid_qty)) {
        return std::unexpected("Empty, invalid or malformed bid quantity");
      }

      std::expected<std::int64_t, std::string> bid_px =
          ParsePrice(row["BidPrice"].get_sv(), "BidPrice");
      if (!bid_px) {
        return std::unexpected(bid_px.error());
      }

      std::uint32_t ask_qty;
      if (!row["AskQty"].try_get(ask_qty)) {
        return std::unexpected("Emtpy, invalid or malformed ask quantity");
      }

      std::expected<std::int64_t, std::string> ask_px =
          ParsePrice(row["AskPrice"].get_sv(), "AskPrice");
      if (!ask_px) {
        return std::unexpected(ask_px.error());
      }

      market_data::Quote quote{symbol,  *ts_ns,  bid_qty,
                               *bid_px, ask_qty, *ask_px};
      out.push_back(quote);
    }
  } catch (const std::exception& e) {
    std::unexpected(std::format("Failed to read CSV '{}': {}",
                                filepath_.string(), e.what()));
  }

  return out.size();
}

std::expected<std::size_t, std::string> CsvWrapper::ReadTrades(
    std::size_t num_trades, std::vector<market_data::Trade>& out) const {
  out.clear();
  out.reserve(num_trades);

  try {
    csv::CSVRow row;
    // reader_->read_row() can throw
    while (out.size() < num_trades && reader_->read_row(row)) {
      // Order-entry client sends only trade rows.
      if (row["Type"].get_sv() != "T") {
        continue;
      }

      // TODO: useful to debug correctness of parsing
      // std::cout << "symbol=" << row["Symbol"].get_sv()
      //           << " | timestamp=" << row["Timestamp"].get_sv()
      //           << " | bid_qty=" << row["BidQty"].get_sv()
      //           << " | bid_px=" << row["BidPrice"].get_sv()
      //           << " | ask_qty=" << row["AskQty"].get_sv()
      //           << " | ask_px=" << row["AskPrice"].get_sv() << '\n';

      std::string tmp_px_str;
      const std::string_view symbol_sv = row["Symbol"].get_sv();
      if (symbol_sv.empty() || symbol_sv.size() > kSymbolSize) {
        return std::unexpected("Invalid or malformed symbol encountered.");
      }

      Symbol symbol{};
      std::ranges::copy(symbol_sv, symbol.begin());

      std::expected<TimestampNs, std::string> ts_ns =
          ParseTimestamp(row["Timestamp"].get_sv());
      if (!ts_ns) {
        return std::unexpected(ts_ns.error());
      }

      Quantity qty;
      if (!row["Qty"].try_get(qty)) {
        return std::unexpected("Empty, invalid or malformed bid quantity");
      }

      std::expected<Price, std::string> px =
          ParsePrice(row["Price"].get_sv(), "Price");
      if (!px) {
        return std::unexpected(
            std::format("Error parsing price: {}", px.error()));
      }

      // TODO: add trade ID param? let client generate and pass in here.
      const std::int64_t id = 0;

      const char aggressor = row["Aggressor"].get_sv().front();
      if (aggressor == '\0') {
        return std::unexpected("Aggressor value is empty");
      }
      if (aggressor != 'B' && aggressor != 'S' && aggressor != '?') {
        return std::unexpected(
            std::format("Aggressor value is invalid: {}", aggressor));
      }

      market_data::Trade trade{symbol, *ts_ns, qty, *px, aggressor, id};
      out.push_back(trade);
    }
  } catch (const std::exception& e) {
    std::unexpected(std::format("Failed to read CSV '{}': {}",
                                filepath_.string(), e.what()));
  }

  return out.size();
}

}  // namespace slipstream::replay
