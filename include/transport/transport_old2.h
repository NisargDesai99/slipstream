#ifndef SLIPSTREAM_TRANSPORT_NEW_H
#define SLIPSTREAM_TRANSPORT_NEW_H

#include <arpa/inet.h>
#include <slipstream/market_data.h>
#include <slipstream/order_entry.h>
#include <sys/socket.h>
#include <unistd.h>

#include <expected>
#include <variant>

namespace slipstream::transport {

using Message = std::variant<market_data::MarketDataMessage,
                             order_entry::OrderEntryMessage>;

class IFeedTransport {
 public:
  virtual ~IFeedTransport() = default;
  virtual void OnMessage(const Message& msg) = 0;
};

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

enum class Type { Server, Client };
enum class SocketStatus { Initialized, Failed };

class TcpSocket : public IFeedTransport {
 public:
  TcpSocket(sockaddr_in address, Type type) : address_{address}, type{type_} {}

  // TODO: handle copy/move ctor/operators

  ~TcpSocket() override { Stop(); }

  std::expected<bool, std::string> Initialize() {
    if (type_ == Type::Server) {
      // create socket
      socket_fd_ = Fd{socket(AF_INET, SOCK_STREAM, 0)};
      InitializeServer(socket_fd_);
      return true;
    }

    if (type_ == Type::Client) {
      InitializeClient(socket_fd_);
      return true;
    }

    // TODO: error
    return std::unexpected(
        "Failed to initialize the socket and start any connections");
  }

  void Stop() {
    // close connection and socket
    socket_fd_.~Fd();
  }

 private:
  std::expected<Fd, std::string> InitializeServer(const Fd& socket_fd) {
    // bind
    if (bind(socket_fd.get(), reinterpret_cast<sockaddr*>(&address_),
             sizeof(address_)) < 0) {
      // error
    }
    // listen
    if (listen(socket_fd.get(), 2) < 0) {
      // error
    }
    // accept
    const int result = accept(socket_fd.get(), nullptr, nullptr);
    if (result < 0) {
      // error
    }
    auto connection_fd = Fd{result};
    return connection_fd;
  }

  std::expected<Fd, std::string> InitializeClient(const Fd& socket_fd) {
    // bind
    if (bind(socket_fd.get(), reinterpret_cast<sockaddr*>(&address_),
             sizeof(address_)) < 0) {
      // error
    }
    // listen
    if (listen(socket_fd.get(), 2) < 0) {
      // error
    }
    // accept
    const int result = accept(socket_fd.get(), nullptr, nullptr);
    if (result < 0) {
      // error
    }
    auto connection_fd = Fd{result};
    return connection_fd;
  }

  sockaddr_in address_;
  Type type_;
  Fd socket_fd_;
};

}  // namespace slipstream::transport

#endif  // SLIPSTREAM_TRANSPORT_NEW_H
