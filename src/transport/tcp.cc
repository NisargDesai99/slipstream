#include <sys/socket.h>
#include <sys/time.h>
#include <transport/fd.h>
#include <transport/tcp.h>

#include <cerrno>
#include <chrono>
#include <cstddef>
#include <expected>
#include <span>
#include <system_error>

namespace transport {
namespace {
// Socket timeouts bound a blocking syscall. Recompute the remaining time
// after partial progress or EINTR so one frame retains its absolute deadline.
std::expected<void, std::error_code> SetTimeout(
    int fd, int option, TcpConnection::Deadline deadline, bool& enabled) {
  timeval timeout{};
  const bool finite = deadline != TcpConnection::Deadline::max();
  if (finite) {
    const auto remaining = deadline - std::chrono::steady_clock::now();
    if (remaining <= decltype(remaining)::zero()) {
      return std::unexpected(std::make_error_code(std::errc::timed_out));
    }
    const auto micros =
        std::chrono::ceil<std::chrono::microseconds>(remaining).count();
    timeout.tv_sec = static_cast<decltype(timeout.tv_sec)>(micros / 1'000'000);
    timeout.tv_usec =
        static_cast<decltype(timeout.tv_usec)>(micros % 1'000'000);
  } else if (!enabled) {
    return {};  // Ordinary feed reads need only recv().
  }
  if (setsockopt(fd, SOL_SOCKET, option, &timeout, sizeof(timeout)) < 0) {
    return std::unexpected(std::error_code(errno, std::generic_category()));
  }
  enabled = finite;
  return {};
}
}  // namespace

std::expected<std::size_t, std::error_code> TcpConnection::ReceiveSome(
    std::span<std::byte> destination, Deadline deadline) {
  if (destination.empty()) {
    return std::size_t{0};
  }
  while (true) {
    if (auto timeout = SetTimeout(socket_.get(), SO_RCVTIMEO, deadline,
                                  receive_timeout_enabled_);
        !timeout) {
      return std::unexpected(timeout.error());
    }
    const auto received =
        recv(socket_.get(), destination.data(), destination.size(), 0);
    if (received >= 0) {
      return static_cast<std::size_t>(received);
    }
    if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
      return std::unexpected(std::error_code(errno, std::generic_category()));
    }
  }
}

std::expected<void, std::error_code> TcpConnection::SendAll(
    std::span<const std::byte> bytes, Deadline deadline) {
#ifdef SO_NOSIGPIPE
  const int enabled = 1;
  if (setsockopt(socket_.get(), SOL_SOCKET, SO_NOSIGPIPE, &enabled,
                 sizeof(enabled)) < 0) {
    return std::unexpected(std::error_code(errno, std::generic_category()));
  }
#endif
  int flags = 0;
#ifdef MSG_NOSIGNAL
  flags |= MSG_NOSIGNAL;
#endif
  while (!bytes.empty()) {
    if (auto timeout = SetTimeout(socket_.get(), SO_SNDTIMEO, deadline,
                                  send_timeout_enabled_);
        !timeout) {
      return std::unexpected(timeout.error());
    }
    const auto sent = send(socket_.get(), bytes.data(), bytes.size(), flags);
    if (sent > 0) {
      bytes = bytes.subspan(static_cast<std::size_t>(sent));
    } else if (sent == 0) {
      return std::unexpected(std::make_error_code(std::errc::broken_pipe));
    } else if (errno != EINTR && errno != EAGAIN && errno != EWOULDBLOCK) {
      return std::unexpected(std::error_code(errno, std::generic_category()));
    }
  }
  return {};
}

std::expected<TcpConnection, std::error_code> TcpListener::Accept() {
  while (true) {
    const int fd = accept(socket_.get(), nullptr, nullptr);
    if (fd >= 0) {
      return TcpConnection{Fd{fd}};
    }
    if (errno != EINTR) {
      return std::unexpected(std::error_code(errno, std::generic_category()));
    }
  }
}
}  // namespace transport
