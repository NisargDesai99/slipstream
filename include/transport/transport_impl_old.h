#ifndef SLIPSTREAM_TRANSPORT_IMPL_H
#define SLIPSTREAM_TRANSPORT_IMPL_H

#include <netinet/in.h>
#include <sys/socket.h>
#include <transport/transport_old.h>
#include <unistd.h>

#include <expected>
#include <string>
#include <vector>

namespace transport {
class TransportImpl {
 public:
  // expected endpoint format: <host>:<port>
  static std::expected<std::unique_ptr<TransportImpl>, std::string>
  CreateTransportImpl(
      const std::function<void(const Message& msg)>& on_message) {
    std::unique_ptr<TransportImpl> result =
        std::make_unique<TransportImpl>(on_message);

    return std::make_unique<TransportImpl>(endpoints, server_fd, address);
  }

  std::expected<bool, std::string> Start() {
    if (listen(server_fd_, 3) < 0) {
      close(server_fd_);
      return std::unexpected("Listen failed\n");
    }
    std::cout << std::format("Server is listening on port {}\n", port_);

    // Accept a client connection (blocks until a client connects)
    sockaddr_in client_address{};
    socklen_t client_len = sizeof(client_address);
    int client_socket =
        accept(server_fd_, reinterpret_cast<struct sockaddr*>(&client_address),
               &client_len);
    if (client_socket < 0) {
      close(server_fd_);
      return std::unexpected("Accept failed\n");
    }
    std::cout << "Client connected successfully!\n";

    // Read data from the client and echo it back
    char buffer[1024] = {0};
    std::ssize_t bytes_read =
        recv(client_socket, buffer, sizeof(buffer) - 1, 0);
    if (bytes_read > 0) {
      std::cout << "Received from client: " << buffer << "\n";
    }
    return true;
  }

  ~TransportImpl() override {
    close(client_socket_);
    close(server_fd_);
  }

 private:
  TransportImpl(const std::function<void(const Message& msg)>& on_message)
      : on_message_{on_message} {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
      std::cerr << "Socket creation failed\n";
      return std::unexpected("Socket creation failed\n");
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;  // Listen on all network interfaces
    address.sin_port = htons(8080);        // Convert port to network byte order

    if (bind(server_fd, reinterpret_cast<struct sockaddr*>(&address),
             sizeof(address)) < 0) {
      close(server_fd);
      return std::unexpected("Socket binding failed\n");
    }
  }

  struct TcpState {};

  int server_fd_{-1};
  int client_socket_{-1};
  sockaddr_in address_{};
  std::string host_{};
  std::string port_{};

  const std::function<void(const Message& m)> on_message_;
};
}  // namespace transport

#endif  // SLIPSTREAM_TRANSPORT_IMPL_H
