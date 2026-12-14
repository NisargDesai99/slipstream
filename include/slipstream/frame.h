#ifndef SLIPSTREAM_SHARED_H
#define SLIPSTREAM_SHARED_H

#include <cstddef>
#include <cstdint>

namespace slipstream::frame {

enum class MessageType : uint8_t {
  Quote = 1,
  Trade = 2,
  Heartbeat = 3,
  SessionControl = 4,
  NewOrder = 10,
  ExecReport = 11,
  ReplayReady = 20,
  ReplayStart = 21,
  ReplayStartAck = 22,
  ReplayProgress = 23,
};

inline constexpr std::size_t kFrameHeaderSize = 4;
inline constexpr std::uint8_t kVersion = 1;

// NOTE: May be necessary for decode, but might be inferrable during an encode
struct FrameHeader {
  std::uint16_t body_len;
  std::uint8_t message_type;
  std::uint8_t version;
};

inline constexpr std::uint16_t kQuoteBodySize = 44;
inline constexpr std::uint16_t kTradeBodySize = 41;
inline constexpr std::uint16_t kHeartbeatBodySize = 8;
inline constexpr std::uint16_t kSessionControlBodySize = 9;
inline constexpr std::uint16_t kNewOrderBodySize = 50;
inline constexpr std::uint16_t kExecReportBodySize = 30;

}  // namespace slipstream::frame

#endif  // SLIPSTREAM_SHARED_H
