#ifndef SLIPSTREAM_FD_H
#define SLIPSTREAM_FD_H

#include <unistd.h>

#include <utility>

namespace transport {
// Exactly one object owns each descriptor, including accepted connections.
class Fd {
 public:
  explicit Fd(const int fd = -1) : fd_(fd) {}

  Fd(const Fd&) = delete;
  Fd& operator=(const Fd&) = delete;

  Fd(Fd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}

  Fd& operator=(Fd&& other) noexcept {
    if (this == &other) {
      return *this;
    }
    if (fd_ >= 0) {
      close(fd_);
    }
    fd_ = std::exchange(other.fd_, -1);
    return *this;
  }

  ~Fd() {
    if (fd_ >= 0) {
      close(fd_);
    }
  }

  int get() const { return fd_; }

 private:
  int fd_{-1};
};
}  // namespace transport

#endif  // SLIPSTREAM_FD_H
