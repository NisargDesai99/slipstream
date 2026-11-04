#ifndef SLIPSTREAM_TCP_H
#define SLIPSTREAM_TCP_H

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <utils/spsc.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <expected>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>

namespace transport {

enum class Medium {
  TCP,
  gRPC,
  UDPMulticast,
};

inline Medium ParseTransportMedium(const std::string transport_medium) {
  std::string normalized = transport_medium;
  for (char& ch : normalized) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  const bool has_tcp = normalized.contains("tcp");
  const bool has_grpc = normalized.contains("grpc");
  const bool has_udp_multicast = normalized.contains("udp-multicast");
  if (static_cast<int>(has_tcp) + static_cast<int>(has_grpc) +
          static_cast<int>(has_udp_multicast) >
      1) {
    throw std::invalid_argument("Ambiguous transport medium '" +
                                transport_medium + "'");
  }
  if (has_tcp) {
    return Medium::TCP;
  }
  if (has_grpc) {
    return Medium::gRPC;
  }
  if (has_udp_multicast) {
    return Medium::UDPMulticast;
  }
  throw std::invalid_argument(
      "Invalid transport medium '" + transport_medium +
      "' provided: expected a name containing tcp, grpc, or udp-multicast");
}

// Exactly one object owns each descriptor, including accepted connections.
class Fd {
 public:
  explicit Fd(const int fd = -1) : fd_(fd) {
    // TODO: throw if fd == -1 still?
  }
  Fd(const Fd&) = delete;
  Fd& operator=(const Fd&) = delete;
  Fd(Fd&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
  Fd& operator=(Fd&& other) noexcept {
    if (this == &other) return *this;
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

constexpr std::size_t kRecvBufferSize = 1024;

class Endpoint {
 public:
  // TODO: might be dead code now, remove?
  static std::expected<Endpoint, std::string> ParseEndpoint(
      std::string_view host_port) {
    const auto separator = host_port.find(':');
    if (separator == std::string_view::npos || separator == 0 ||
        separator + 1 == host_port.size()) {
      return std::unexpected("expected IPv4:port, for example 127.0.0.1:9000");
    }

    std::string host{host_port.substr(0, separator)};
    in_addr address{};
    if (host.find('\0') != std::string::npos ||
        ::inet_pton(AF_INET, host.c_str(), &address) != 1) {
      return std::unexpected("host must be a numeric IPv4 address");
    }

    const auto port_text = host_port.substr(separator + 1);
    std::uint16_t port{};
    const char* end = port_text.data() + port_text.size();
    const auto [ptr, error] = std::from_chars(port_text.data(), end, port);
    if (error != std::errc{} || ptr != end || port == 0) {
      return std::unexpected("port must be an integer in [1, 65535]");
    }

    return Endpoint{std::move(host), port};
  }

  Endpoint() = default;
  Endpoint(const std::string_view host, const std::uint16_t port)
      : host_{std::move(host)}, port_{port} {}

  [[nodiscard]] std::string_view host() const noexcept { return host_; }
  [[nodiscard]] std::uint16_t port() const noexcept { return port_; }
  std::string& host() noexcept { return host_; }
  std::uint16_t& port() noexcept { return port_; }

 private:
  std::string host_;
  std::uint16_t port_;
};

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
