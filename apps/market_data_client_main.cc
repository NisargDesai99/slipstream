#include <slipstream/wire/encoder.h>
#include <slipstream/wire/market_data.h>
#include <slipstream/wire/shared.h>

#include <csv.hpp>
#include <iostream>
#include <sstream>
#include <string>

std::uint64_t ParseTimestamp(std::string_view timestamp) {
  auto now = std::chrono::system_clock::now();
  auto today = std::chrono::floor<std::chrono::days>(now);
  std::istringstream ts_stream((timestamp.data()));
  int hours;
  int minutes;
  double seconds;
  char colon;
  if (ts_stream >> hours >> colon >> minutes >> colon >> seconds) {
    const auto total_ms = std::chrono::hours(hours) +
                          std::chrono::minutes(minutes) +
                          std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::duration<double>(seconds));
    const auto final_tp = today + total_ms;
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            final_tp.time_since_epoch())
            .count());
  }
}

int main(int argc, char* argv[]) {
  csv::CSVFormat format;
  format.delimiter(',')
      .header_row(20)
      .variable_columns(csv::VariableColumnPolicy::THROW)
      .threading(false);

  try {
    csv::CSVReader reader(argv[1], format);
    int max_read = 10;
    for (csv::CSVRow& row : reader) {
      const auto type = row["Type"].get_sv();
      // Market-data client sends only quote rows.
      if (type != "Q") {
        continue;
      }
      std::cout << "symbol=" << row["Symbol"].get_sv()
                << " | timestamp=" << row["Timestamp"].get_sv()
                << " | bid_qty=" << row["BidQty"].get_sv()
                << " | bid_px=" << row["BidPrice"].get_sv()
                << " | ask_qty=" << row["AskQty"].get_sv()
                << " | ask_px=" << row["AskPrice"].get_sv() << '\n';

      std::string tmp_px_str;
      const std::string_view symbol_sv = row["Symbol"].get_sv();
      if (symbol_sv.empty() ||
          symbol_sv.size() > slipstream::market_data::kSymbolSize) {
        std::cerr << "Malformed symbol" << std::endl;
      }

      slipstream::market_data::Symbol symbol{};
      std::ranges::copy(symbol_sv, symbol.begin());
      std::uint64_t ts_ns = ParseTimestamp(row["Timestamp"].get_sv());

      std::uint32_t bid_qty;
      if (!row["BidQty"].try_get(bid_qty)) {
        std::cerr << "Failed to get bid quantity" << std::endl;
      }

      std::int64_t bid_px;
      tmp_px_str = row["BidPrice"].get<std::string>();
      std::erase(tmp_px_str, '.');
      std::from_chars(tmp_px_str.data(), tmp_px_str.data() + tmp_px_str.size(),
                      bid_px);

      std::uint32_t ask_qty;
      if (!row["AskQty"].try_get(ask_qty)) {
        std::cerr << "Failed to get ask quantity" << std::endl;
      }

      std::int64_t ask_px;
      tmp_px_str = row["AskPrice"].get<std::string>();
      std::erase(tmp_px_str, '.');
      std::from_chars(tmp_px_str.data(), tmp_px_str.data() + tmp_px_str.size(),
                      ask_px);

      slipstream::market_data::Quote quote{symbol, ts_ns,   bid_qty,
                                           bid_px, ask_qty, ask_px};
      std::cout << quote << std::endl;

      max_read--;
      if (max_read == -1) {
        break;
      }
    }
  } catch (const std::exception& error) {
    std::cerr << "Failed to parse CSV: " << error.what() << '\n';
    return 1;
  }

  return 0;
}

// int main() {
//   std::cout << "Starting market data client\n";
//   slipstream::replay::CsvReader csv_reader(
//       "/Users/nisargdesai/quant/slipstream/data/QandT.csv");
//
//   int max_reads = 50;
//   std::expected<std::array<std::string, 5>, std::string> result =
//       csv_reader.Read(5);
//   while (result.has_value() && max_reads > 0) {
//     std::cout << "reads left: " << max_reads << std::endl;
//     result = csv_reader.Read(5);
//     if (result.has_value()) {
//       std::cout << "read values: ";
//       for (const auto& item : result.value()) {
//         std::cout << item << std::endl;
//       }
//     } else {
//       std::cout << "got no value from Read call" << std::endl;
//     }
//     max_reads -= 5;
//   }
//
//   return 0;
// }
