#include <../include/slipstream/wire/market_data.h>
#include <../include/slipstream/wire/shared.h>
#include <slipstream/wire/encoder.h>

#include <iostream>
#include <memory>
#include <queue>
#include <sstream>
#include <string>

#include "../cmake-build-debug-coverage/_deps/csv_parser-src/include/internal/basic_csv_parser_simd.hpp"
#include "replay/csv_wrapper.h"

int main(int argc, char* argv[]) {
  std::unique_ptr<slipstream::replay::CsvWrapper> csv_wrapper;
  if (auto result = slipstream::replay::CsvWrapper::CreateCsvWrapper(argv[1]);
      !result.has_value()) {
    std::cerr << result.error() << std::endl;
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
