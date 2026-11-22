#include <session/order_entry_session.h>
#include <transport/tcp.h>

#include <cstdint>
#include <cxxopts.hpp>
#include <expected>
#include <filesystem>
#include <format>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

std::expected<bool, std::string> ValidateFilePath(std::string_view path_str) {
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

  return true;
}

int main(int argc, char* argv[]) {
  std::string csv_path;
  std::string host;
  std::uint16_t port = 0;
  cxxopts::Options options(argv[0], "Order entry replay client");
  options.add_options()("csv", "CSV file to replay",
                        cxxopts::value<std::string>(csv_path))(
      "host", "Host address", cxxopts::value<std::string>(host))(
      "port", "TCP port (1-65535)", cxxopts::value<std::uint16_t>(port))(
      "h,help", "Show usage");

  try {
    const auto args = options.parse(argc, argv);
    if (args.count("help")) {
      std::cout << options.help() << '\n';
      return 0;
    }
    if (!args.count("csv") || !args.count("host") || !args.count("port")) {
      std::cerr << "Error: --csv, --host, and --port are required.\n"
                << options.help() << '\n';
      return 1;
    }
  } catch (const cxxopts::exceptions::exception& error) {
    std::cerr << "Error parsing arguments: " << error.what() << '\n'
              << options.help() << '\n';
    return 1;
  }
  if (host.empty() || port == 0) {
    std::cerr
        << "Error: --host must be nonempty and --port must be in [1, 65535].\n";
    return 1;
  }

  // validate file path
  if (auto result = ValidateFilePath(csv_path); !result.has_value()) {
    std::cerr << "Error found with provided file path: " << result.error()
              << '\n';
    return 1;
  }

  std::cout << "Creating Order Entry session" << std::endl;
  transport::Endpoint endpoint{host, port};
  auto create_session = order_entry::OrderEntrySession::CreateOrderEntrySession(
      csv_path, endpoint);
  if (!create_session) {
    std::cerr << std::format("Error starting Order Entry session: {}",
                             create_session.error())
              << std::endl;
    return 1;
  }

  std::cout << "Starting Order Entry client" << std::endl;
  order_entry::OrderEntrySession session = std::move(create_session.value());
  if (auto result = session.Run(); !result) {
    std::cerr << "Replay failed: " << result.error() << '\n';
    return 1;
  }

  // std::size_t num_items_to_process = 10;
  // std::vector<slipstream::market_data::Trade> trades(10);
  // std::queue<slipstream::market_data::Trade> transport_queue;
  //
  // for (std::size_t i{0}; i < num_items_to_process * 3; i++) {
  //   std::cout << "Reading " << i << "th set of items" << std::endl;
  //   if (auto read_result =
  //           csv_wrapper->ReadTrades(num_items_to_process, trades);
  //       !read_result.has_value()) {
  //     std::cerr << "Failed to read more data from given CSV file" <<
  //     std::endl; return 1;
  //   }
  //
  //   // push quotes into tcp queue, this may look a lot different later
  //   for (const slipstream::market_data::Trade& trade : trades) {
  //     std::cout << "Pushing trade: " << trade << std::endl;
  //     transport_queue.push(trade);
  //   }
  // }

  return 0;
}
