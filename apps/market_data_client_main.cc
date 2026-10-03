#include <replay/csv_wrapper.h>
#include <slipstream/market_data.h>
#include <slipstream/types.h>

#include <iostream>
#include <memory>
#include <queue>
#include <string>

std::expected<std::filesystem::path, std::string> ValidateFilePath(
    const std::string& path_str) {
  std::filesystem::path path{path_str};
  std::error_code error;
  const std::filesystem::file_status file_status =
      std::filesystem::status(path, error);

  if (error) {
    return std::unexpected("Unable to inspect path : " + error.message());
  }
  if (!std::filesystem::exists(file_status)) {
    return std::unexpected("Path does not exist");
  }
  if (!std::filesystem::is_regular_file(file_status)) {
    return std::unexpected("Path is not a regular file");
  }

  return path;
}

int main(int argc, char* argv[]) {
  std::cout << "Starting the Market Data Client" << std::endl;

  // validate args
  std::cout << argc << std::endl;
  if (argc < 2) {
    std::cerr << "Error: No CSV file provided!\n";
    std::cout << "Usage: " << argv[0] << " <csv file path>\n";
    return 1;
  }

  // validate file path
  if (auto result = ValidateFilePath(argv[1]); !result.has_value()) {
    std::cerr << "Error found with provided file path: " << result.error();
    return 1;
  }

  // TODO: maybe these should come from slipstream server
  // get session start timestamp
  const auto timestamp_ns = static_cast<slipstream::TimestampNs>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::floor<std::chrono::days>(
              std::chrono::system_clock::now())
              .time_since_epoch())
          .count());

  std::unique_ptr<slipstream::replay::CsvWrapper> csv_wrapper;
  if (auto result = slipstream::replay::CsvWrapper::CreateCsvWrapper(
          argv[1], timestamp_ns);
      !result.has_value()) {
    std::cerr << "Error setting up the CSV parser: " << result.error()
              << std::endl;
    return 1;
  } else {
    csv_wrapper = std::move(result.value());
  }

  std::size_t num_items_to_process = 10;
  std::vector<slipstream::market_data::Quote> quotes(10);
  std::queue<slipstream::market_data::Quote> transport_queue;

  for (std::size_t i{0}; i < num_items_to_process * 3; i++) {
    std::cout << "Reading " << i << "th set of items" << std::endl;
    if (auto read_result =
            csv_wrapper->ReadQuotes(num_items_to_process, quotes);
        !read_result.has_value()) {
      std::cerr << "Failed to read more data from given CSV file" << std::endl;
      return 1;
    }

    // push quotes into tcp queue, this may look a lot different later
    for (const slipstream::market_data::Quote& quote : quotes) {
      std::cout << "Pushing quote: " << quote << std::endl;
      transport_queue.push(quote);
    }
  }

  return 0;
}
