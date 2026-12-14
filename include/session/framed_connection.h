#ifndef SLIPSTREAM_FRAMED_CONNECTION_H
#define SLIPSTREAM_FRAMED_CONNECTION_H

#include <slipstream/codec/decoder.h>
#include <slipstream/codec/encoder.h>
#include <transport/tcp.h>

#include <array>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

namespace slipstream::session {
// Reads exactly one frame, leaving following bytes in the socket for the
// next reader. Handshake and feed readers must use the connection sequentially.
class FramedConnection {
 public:
  using Deadline = transport::TcpConnection::Deadline;

  explicit FramedConnection(transport::TcpConnection& connection)
      : connection_{connection} {}

  std::optional<std::vector<std::byte>> Read(
      Deadline deadline = Deadline::max());

  template <typename T>
  T ReadFrame(Deadline deadline) {
    auto bytes = Read(deadline);
    if (!bytes) {
      throw std::runtime_error("Peer disconnected during startup");
    }

    T message{};
    if (auto result = decoder::Decode(*bytes, message); !result) {
      throw std::runtime_error(std::string{decoder::to_string(result.error())});
    }
    return message;
  }

  template <typename T>
  void WriteFrame(const T& message, Deadline deadline) {
    std::array<std::byte, frame::kFrameHeaderSize + T::kBodySize> bytes{};
    if (!encoder::Encode(message, bytes)) {
      throw std::runtime_error("Cannot encode replay control message");
    }

    if (auto sent = connection_.SendAll(bytes, deadline); !sent) {
      throw std::system_error(sent.error(), "Send frame");
    }
  }

 private:
  bool ReadExact(std::span<std::byte> bytes, Deadline deadline, bool allow_eof);
  transport::TcpConnection& connection_;
};
}  // namespace slipstream::session

#endif
