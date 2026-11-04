#ifndef SLIPSTREAM_TCP_H
#define SLIPSTREAM_TCP_H

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <transport/endpoint.h>
#include <transport/fd.h>
#include <unistd.h>
#include <utils/spsc.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

namespace transport {

constexpr std::size_t kRecvBufferSize = 1024;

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

  void SendAll(std::string_view bytes);

  // Receive into the caller's buffer; report bytes received, EOF, or error.
  template <typename T>
  std::expected<std::size_t, std::error_code> Receive(
      utils::SPSC<T>& spsc, const std::string_view trade_symbol,
      const std::function<void(const T&)>& on_message) {
    char buffer[kRecvBufferSize];
    int current_buffer_size = 0;
    while (true) {
      if (ssize_t received = recv(socket_.get(), buffer, 1024, 0);
          received >= 0) {
        // TODO: this should not return here. It should deserialize the message.
        // Or should I let the caller handle deserialize?
        current_buffer_size += received;
        std::cout << std::format("Received {} bytes", received) << std::endl;

        return static_cast<std::size_t>(received);
      }
      if (errno == EINTR) {
        continue;  // Interrupted by a signal; retry.
      }
      const int error = errno;
      return std::unexpected(std::error_code(error, std::generic_category()));
    }
  }

 private:
  friend class TcpListener;
  Fd socket_;  // Already closes its descriptor automatically.
  explicit TcpConnection(Fd socket) : socket_(std::move(socket)) {}
};

class TcpListener {
 public:
  static std::expected<TcpListener, std::error_code> Listen(
      const Endpoint& local) {
    Fd socket_fd = Fd{socket(AF_INET, SOCK_STREAM, 0)};
    if (socket_fd.get() < 0) {
      return std::unexpected(std::error_code(errno, std::generic_category()));
    }

    // Allow rebinding after a server instance exits?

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
  std::expected<TcpConnection, std::error_code> Accept() {
    while (true) {
      const int fd = accept(socket_.get(), nullptr, nullptr);
      if (fd >= 0) {
        return TcpConnection{Fd(fd)};
      }

      const int error = errno;
      if (error == EINTR) {
        continue;
      }

      return std::unexpected(std::error_code(error, std::generic_category()));
    }
  }

 private:
  Fd socket_;
  explicit TcpListener(Fd socket) : socket_{std::move(socket)} {}
};
}  // namespace transport

#endif  // SLIPSTREAM_TCP_H
