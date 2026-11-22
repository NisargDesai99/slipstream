#ifndef SLIPSTREAM_UTILS_SPSC_H
#define SLIPSTREAM_UTILS_SPSC_H

#include <bit>
#include <iostream>
#include <new>
#include <stdexcept>

namespace utils {

template <typename T>
class SPSC {
 public:
  explicit SPSC(std::size_t capacity = 128) : capacity_{capacity} {
    static_assert(std::is_default_constructible_v<T>,
                  "SPSC storage requires default-constructible elements.");
    static_assert(std::is_copy_assignable_v<T>,
                  "Push requires copy-assignable elements.");
    static_assert(std::is_copy_constructible_v<T>,
                  "Pop requires copy-constructible elements.");

    if (!std::has_single_bit(capacity)) {
      throw std::invalid_argument(
          "SPSC capacity must be a nonzero power of two.");
    }
    data_ = std::make_unique<T[]>(capacity);
  }

  bool Push(const T& item) {
    std::cout << std::format("Pushing item from tid = {}",
                             std::this_thread::get_id())
              << std::endl;

    const std::size_t write = write_count_.load(std::memory_order_relaxed);
    const std::size_t read = read_count_.load(std::memory_order_acquire);

    if (write - read == capacity_) {
      return false;
    }

    data_[write & (capacity_ - 1)] = item;
    write_count_.store(write + 1, std::memory_order_release);
    return true;
  }

  std::expected<T, std::string> Pop() {
    std::cout << std::format("Popping item from tid = {}",
                             std::this_thread::get_id())
              << std::endl;
    const auto read = read_count_.load(std::memory_order_relaxed);
    const auto write = write_count_.load(std::memory_order_acquire);

    if (read == write) {
      return std::unexpected("SPSC queue is empty.");
    }

    T item = data_[read & (capacity_ - 1)];
    read_count_.store(read + 1, std::memory_order_release);
    return item;
  }

  [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }

  // Currently, this implementation will only work for consumer
  [[nodiscard]] std::size_t size() const noexcept {
    const std::size_t write = write_count_.load(std::memory_order_relaxed);
    const std::size_t read = read_count_.load(std::memory_order_relaxed);
    return write - read;
  }

  // Currently, this implementation will only work for consumer
  [[nodiscard]] bool empty() const {
    const std::size_t write = write_count_.load(std::memory_order_relaxed);
    const std::size_t read = read_count_.load(std::memory_order_relaxed);
    return write == read;
  }

 private:
  std::size_t capacity_{0};
  alignas(std::hardware_destructive_interference_size)
      std::atomic<std::size_t> read_count_{0};
  alignas(std::hardware_destructive_interference_size)
      std::atomic<std::size_t> write_count_{0};
  std::unique_ptr<T[]> data_;
};

}  // namespace utils

#endif  // SLIPSTREAM_UTILS_SPSC_H
