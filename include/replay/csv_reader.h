//
// Created by Nisarg Desai on 9/29/26.
//

#ifndef SLIPSTREAM_REPLAY_CSV_READER_H
#define SLIPSTREAM_REPLAY_CSV_READER_H

#include <array>
#include <expected>
#include <fstream>
#include <iostream>
#include <string>

// TODO: standardize error codes

namespace slipstream::replay {
class CsvReader {
 public:
  explicit CsvReader(std::string_view filename) : filename_{filename} {
    std::cout << "Setting up CSV reader" << std::endl;
    std::ifstream f(std::string{filename});
    if (!f.is_open()) {
      std::cerr << "Failed to open CSV file" << std::endl;
      throw std::exception();
    }
    if (f.bad()) {
      std::cerr << "I/O error occurred" << std::endl;
      throw std::exception();
    }
    file_ = std::make_unique<std::ifstream>(std::move(f));
  }

  [[nodiscard]] std::expected<std::array<std::string, 5>, std::string> Read(
      std::size_t line_count) const {
    std::array<std::string, 5> result;
    std::size_t idx = 0;

    std::cout << "Starting read loop" << std::endl;
    while (idx < line_count) {
      std::string tmp;
      if (file_->eof()) {
        std::cout << "Reached end of file... exiting." << std::endl;
        return result;
      }
      std::getline(*file_, result[idx]);
      idx++;
    }
    return result;
  }

  CsvReader(const CsvReader& other) = delete;
  CsvReader(CsvReader&& other) noexcept = delete;
  CsvReader& operator=(const CsvReader& other) = delete;
  CsvReader& operator=(CsvReader&& other) noexcept = delete;

 private:
  static std::expected<std::unique_ptr<std::ifstream>, std::string> open_file(
      const std::string_view filename) noexcept {
    std::ifstream f(std::string{filename});
    if (!f.is_open()) {
      return std::unexpected("Error opening file " + std::string{filename});
    }
    return std::make_unique<std::ifstream>(std::move(f));
  }

  std::string filename_;
  std::unique_ptr<std::ifstream> file_;
};
}  // namespace slipstream::replay

#endif  // SLIPSTREAM_REPLAY_CSV_READER_H
