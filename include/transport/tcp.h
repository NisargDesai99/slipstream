#ifndef SLIPSTREAM_TCP_H
#define SLIPSTREAM_TCP_H

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <transport/endpoint.h>
#include <transport/fd.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

namespace transport {

class TcpConnection {
 public:
  // Retry failed connections every 250 ms for 10 seconds, returning the last
  // error on exhaustion. A blocking connect() can exceed the retry deadline.
  static std::expected<TcpConnection, std::error_code> Connect(
      const Endpoint& remote) {
    // set up address
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(remote.port());

    // parse ip address
    const std::string host_text{remote.host()};
    const int parsed = inet_pton(AF_INET, host_text.c_str(), &address.sin_addr);
    if (parsed == 0) {
      return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }
    if (parsed < 0) {
      return std::unexpected(std::error_code(errno, std::generic_category()));
    }

    const auto retry_deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (true) {
      std::error_code error;
      {
        // Each attempt needs a fresh socket; close failed sockets before
        // waiting.
        Fd socket_fd{socket(AF_INET, SOCK_STREAM, 0)};
        if (socket_fd.get() < 0) {
          return std::unexpected(
              std::error_code(errno, std::generic_category()));
        }

        if (connect(socket_fd.get(),
                    reinterpret_cast<const sockaddr*>(&address),
                    sizeof(address)) == 0) {
          return TcpConnection{std::move(socket_fd)};
        }
        error = std::error_code(errno, std::generic_category());
      }

      const auto now = std::chrono::steady_clock::now();
      if (now >= retry_deadline) {
        return std::unexpected(error);
      }
      std::this_thread::sleep_until(
          std::min(now + std::chrono::milliseconds(250), retry_deadline));
      if (std::chrono::steady_clock::now() >= retry_deadline) {
        return std::unexpected(error);
      }
    }
  }

  // delete copying
  TcpConnection(const TcpConnection&) = delete;
  TcpConnection& operator=(const TcpConnection&) = delete;
  // Support moving: transfer socket ownership to another object.
  TcpConnection(TcpConnection&&) noexcept = default;
  TcpConnection& operator=(TcpConnection&&) noexcept = default;

  using Deadline = std::chrono::steady_clock::time_point;

  std::expected<std::size_t, std::error_code> ReceiveSome(
      std::span<std::byte> destination, Deadline deadline = Deadline::max());

  std::expected<void, std::error_code> SendAll(
      std::span<const std::byte> bytes, Deadline deadline = Deadline::max());

  std::expected<void, std::error_code> SendAll(std::string_view bytes) {
    return SendAll(std::as_bytes(std::span{bytes.data(), bytes.size()}));
  }

  // Wake blocked readers/writers. The owning Fd closes after workers join.
  void Shutdown() noexcept { shutdown(socket_.get(), SHUT_RDWR); }

  void ShutdownRead() noexcept { shutdown(socket_.get(), SHUT_RD); }

  void ShutdownWrite() noexcept { shutdown(socket_.get(), SHUT_WR); }

 private:
  friend class TcpListener;

  Fd socket_;  // Already closes its descriptor automatically.

  // Each direction has one worker. Startup and feed reads are sequential.
  bool receive_timeout_enabled_ = false;
  bool send_timeout_enabled_ = false;

  explicit TcpConnection(Fd socket) : socket_(std::move(socket)) {}
};

class TcpListener {
 public:
  static std::expected<TcpListener, std::error_code> Listen(
      const Endpoint& local) {
    auto socket_fd = Fd{socket(AF_INET, SOCK_STREAM, 0)};
    if (socket_fd.get() < 0) {
      return std::unexpected(std::error_code(errno, std::generic_category()));
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(local.port());

    const std::string host{local.host()};
    const int parsed = inet_pton(AF_INET, host.c_str(), &address.sin_addr);
    if (parsed == 0) {
      return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }
    if (parsed < 0) {
      return std::unexpected(std::error_code(errno, std::generic_category()));
    }

    if (bind(socket_fd.get(), reinterpret_cast<const sockaddr*>(&address),
             sizeof(address)) < 0) {
      return std::unexpected(std::error_code(errno, std::generic_category()));
    }

    if (listen(socket_fd.get(), 1) < 0) {
      return std::unexpected(std::error_code(errno, std::generic_category()));
    }

    return TcpListener{std::move(socket_fd)};
  }

  // Block until a client connects. The returned connection owns a new socket;
  // this listener remains open for subsequent Accept() calls.
  std::expected<TcpConnection, std::error_code> Accept();

 private:
  Fd socket_;

  explicit TcpListener(Fd socket) : socket_{std::move(socket)} {}
};
}  // namespace transport

#endif  // SLIPSTREAM_TCP_H
