#include <session/framed_connection.h>

namespace slipstream::session {
bool FramedConnection::ReadExact(std::span<std::byte> bytes, Deadline deadline,
                                 bool allow_eof) {
  while (!bytes.empty()) {
    auto received = connection_.ReceiveSome(bytes, deadline);
    if (!received) {
      throw std::system_error(received.error(), "Receive frame");
    }
    if (*received == 0) {
      if (allow_eof) {
        return false;
      }
      throw std::runtime_error("Peer disconnected inside a frame");
    }
    allow_eof = false;
    bytes = bytes.subspan(*received);
  }
  return true;
}

std::optional<std::vector<std::byte>> FramedConnection::Read(
    Deadline deadline) {
  std::array<std::byte, frame::kFrameHeaderSize> header{};
  if (!ReadExact(header, deadline, true)) {
    return std::nullopt;
  }
  const auto body_size = std::to_integer<unsigned>(header[0]) |
                         (std::to_integer<unsigned>(header[1]) << 8);
  if (std::to_integer<unsigned>(header[3]) != frame::kVersion) {
    throw std::runtime_error("Unsupported protocol version");
  }
  unsigned expected_size = 0;
  switch (static_cast<frame::MessageType>(header[2])) {
    case frame::MessageType::Quote:
      expected_size = frame::kQuoteBodySize;
      break;
    case frame::MessageType::Trade:
      expected_size = frame::kTradeBodySize;
      break;
    case frame::MessageType::Heartbeat:
      expected_size = frame::kHeartbeatBodySize;
      break;
    case frame::MessageType::SessionControl:
      expected_size = frame::kSessionControlBodySize;
      break;
    case frame::MessageType::NewOrder:
      expected_size = frame::kNewOrderBodySize;
      break;
    case frame::MessageType::ExecReport:
      expected_size = frame::kExecReportBodySize;
      break;
    case frame::MessageType::ReplayReady:
      expected_size = synchronization::Ready::kBodySize;
      break;
    case frame::MessageType::ReplayStart:
      expected_size = synchronization::Start::kBodySize;
      break;
    case frame::MessageType::ReplayStartAck:
      expected_size = synchronization::StartAck::kBodySize;
      break;
    case frame::MessageType::ReplayProgress:
      expected_size = synchronization::Progress::kBodySize;
      break;
    default:
      throw std::runtime_error("Unknown frame type");
  }
  if (body_size != expected_size) {
    throw std::runtime_error("Invalid frame length");
  }
  std::vector<std::byte> bytes(header.begin(), header.end());
  bytes.resize(header.size() + body_size);
  ReadExact(std::span{bytes}.subspan(header.size()), deadline, false);
  return bytes;
}
}  // namespace slipstream::session
