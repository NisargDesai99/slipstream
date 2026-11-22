#include <replay/csv_wrapper.h>
#include <fstream>
#include <array>
#include <slipstream/market_data.h>
#include <slipstream/types.h>

#include <chrono>
#include <expected>
#include <format>
#include <limits>
#include <queue>
#include <string>

namespace slipstream::replay {

namespace {
// Nanoseconds since Unix epoch, using the wrapper's UTC session date.
std::expected<TimestampNs, std::string> ParseTimestamp(
    std::string_view text, TimestampNs session_midnight_time_ns) {
  // Expected format: HH:MM:SS.mmm
  if (text.size() != 12 || text[2] != ':' || text[5] != ':' || text[8] != '.') {
    return std::unexpected("Expected timestamp format HH:MM:SS.mmm");
  }

  for (std::size_t i = 0; i < text.size(); ++i) {
    if (i == 2 || i == 5 || i == 8) {
      continue;
    }

    if (text[i] < '0' || text[i] > '9') {
      return std::unexpected("Timestamp contains a non-digit");
    }
  }

  const auto digits = [&](std::size_t start, std::size_t count) {
    TimestampNs value = 0;
    for (std::size_t i = start; i < start + count; ++i) {
      value = value * 10 + static_cast<TimestampNs>(text[i] - '0');
    }
    return value;
  };

  const TimestampNs hours = digits(0, 2);
  const TimestampNs minutes = digits(3, 2);
  const TimestampNs seconds = digits(6, 2);
  const TimestampNs milliseconds = digits(9, 3);

  if (hours > 23 || minutes > 59 || seconds > 59) {
    return std::unexpected("Timestamp component is out of range");
  }

  const TimestampNs time_of_day_ns =
      ((hours * 60 + minutes) * 60 + seconds) * 1'000'000'000ULL +
      milliseconds * 1'000'000ULL;

  if (session_midnight_time_ns >
      std::numeric_limits<TimestampNs>::max() - time_of_day_ns) {
    return std::unexpected("Timestamp is out of range");
  }

  return session_midnight_time_ns + time_of_day_ns;
}

std::expected<Price, std::string> ParsePrice(std::string_view text,
                                             std::string_view column) {
  std::string invalid = "Found invalid or malformed string\n";
  std::string out_of_range = std::format("{} price is out of range\n", text);
  if (text.empty() ||
      text.find_first_not_of("0123456789.") != std::string_view::npos) {
    return std::unexpected(invalid);
  }

  const std::size_t decimal = text.find('.');
  std::string_view whole_str = text.substr(0, decimal);
  if (whole_str.empty()) {
    return std::unexpected(invalid);
  }

  std::string_view fraction_str;
  Price fraction = 0;
  if (decimal != std::string_view::npos) {
    fraction_str = text.substr(decimal + 1);

    if (fraction_str.empty() || fraction_str.size() > 4 ||
        fraction_str.find('.') != std::string_view::npos) {
      return std::unexpected(invalid);
    }

    const char* first = fraction_str.data();
    const char* last = first + fraction_str.size();
    const auto [ptr, error] = std::from_chars(first, last, fraction);

    if (error != std::errc{} || ptr != last) {
      return std::unexpected(invalid);
    }
  }
  static_assert(kPriceScale == 10'000);
  for (std::size_t digits = fraction_str.size(); digits < 4; ++digits) {
    fraction *= 10;
  }

  Price whole = 0;
  const char* first = whole_str.data();
  const char* last = first + whole_str.size();
  const auto [ptr, error] = std::from_chars(first, last, whole);

  if (error == std::errc::result_out_of_range) {
    return std::unexpected(out_of_range);
  }
  if (error != std::errc{} || ptr != last) {
    return std::unexpected(invalid);
  }

  constexpr Price max_price = std::numeric_limits<Price>::max();
  if (whole > (max_price - fraction) / kPriceScale) {
    return std::unexpected(out_of_range);
  }

  return whole * kPriceScale + fraction;
}
}  // namespace

CsvWrapper::CsvWrapper(std::filesystem::path path, csv::CSVReader reader,
                       TimestampNs session_midnight_time_ns)
    : filepath_{std::move(path)},
      reader_{std::move(reader)},
      session_midnight_time_ns_{session_midnight_time_ns} {}

std::expected<CsvWrapper, std::string> CsvWrapper::CreateCsvWrapper(
    std::string_view path, TimestampNs session_midnight_time_ns) {
  csv::CSVFormat format;
  format.delimiter(',')
      .header_row(20)
      .variable_columns(csv::VariableColumnPolicy::THROW)
      .threading(false);
  try {
    // Inspect the first row before either client filters by type or symbol.
    csv::CSVReader probe{path, format};
    csv::CSVRow first;
    if (!probe.read_row(first)) return std::unexpected("CSV contains no data rows");
    auto timestamp = ParseTimestamp(first["Timestamp"].get_sv(), session_midnight_time_ns);
    if (!timestamp) return std::unexpected(timestamp.error());

    std::ifstream input{std::string{path}, std::ios::binary};
    if (!input) return std::unexpected("Cannot open CSV for dataset identification");
    std::uint64_t hash = 14695981039346656037ULL;
    std::array<char, 8192> buffer{};
    while (input.read(buffer.data(), buffer.size()) || input.gcount() > 0) {
      for (std::streamsize i = 0; i < input.gcount(); ++i) {
        hash ^= static_cast<unsigned char>(buffer[static_cast<std::size_t>(i)]);
        hash *= 1099511628211ULL;
      }
    }
    if (input.bad()) return std::unexpected("Failed to read CSV for dataset identification");
    CsvWrapper result{path, csv::CSVReader{path, format}, session_midnight_time_ns};
    result.first_timestamp_ns_ = *timestamp;
    result.dataset_hash_ = hash;
    return result;
  } catch (const std::exception& error) {
    return std::unexpected(std::string{"Cannot prepare replay: "} + error.what());
  }
}

// TODO: look for a way to deduplicate these
std::expected<std::size_t, std::string> CsvWrapper::ReadQuotes(
    std::size_t num_quotes, std::queue<market_data::Quote>& out) {
  std::size_t quotes_pushed = 0;
  try {
    csv::CSVRow row;
    // reader_->read_row() can throw
    while (quotes_pushed < num_quotes) {
      if (!reader_.read_row(row)) {
        exhausted_ = true;
        break;
      }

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
          ParseTimestamp(row["Timestamp"].get_sv(), session_midnight_time_ns_);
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
      out.push(quote);
      ++quotes_pushed;
    }
  } catch (const std::exception& e) {
    return std::unexpected(std::format("Failed to read CSV '{}': {}",
                                       filepath_.string(), e.what()));
  }

  return quotes_pushed;
}

std::expected<std::size_t, std::string> CsvWrapper::ReadTrades(
    std::size_t num_trades, std::queue<market_data::Trade>& out) {
  std::size_t trades_pushed = 0;
  try {
    csv::CSVRow row;
    // reader_->read_row() can throw
    while (trades_pushed < num_trades) {
      if (!reader_.read_row(row)) {
        exhausted_ = true;
        break;
      }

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
          ParseTimestamp(row["Timestamp"].get_sv(), session_midnight_time_ns_);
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

      const std::string_view aggressor_sv = row["Aggressor"].get_sv();
      if (aggressor_sv.size() != 1) {
        return std::unexpected("Aggressor value is empty");
      }
      const auto aggressor =
          static_cast<market_data::Aggressor>(aggressor_sv.front());
      if (aggressor != market_data::Aggressor::Buy &&
          aggressor != market_data::Aggressor::Sell &&
          aggressor != market_data::Aggressor::Unknown) {
        return std::unexpected(std::format(
            "Aggressor value is invalid: {}. It must be one of [B, S, ?]",
            aggressor_sv));
      }

      // TODO: generate trade ID from order entry client, use some default for
      // now
      std::int64_t id = 100;

      market_data::Trade trade{symbol, *ts_ns, qty, *px, aggressor, id};
      out.push(trade);
      ++trades_pushed;
    }
  } catch (const std::exception& e) {
    return std::unexpected(std::format("Failed to read CSV '{}': {}",
                                       filepath_.string(), e.what()));
  }

  return trades_pushed;
}

}  // namespace slipstream::replay
