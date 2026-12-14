#ifndef SLIPSTREAM_REPLAY_CONTROL_H
#define SLIPSTREAM_REPLAY_CONTROL_H

#include <slipstream/frame.h>
#include <slipstream/types.h>

#include <cstdint>

namespace synchronization {
// Lower bound: every subsequent feed event has ts_ns >= next_ts_ns.
// UINT64_MAX means this replay leg has no more rows (reserved timestamp).
struct Progress {
  slipstream::TimestampNs next_ts_ns;
  static constexpr auto kMessageType =
      slipstream::frame::MessageType::ReplayProgress;
  static constexpr std::uint16_t kBodySize = 8;
};

struct Ready {
  slipstream::TimestampNs
      first_csv_ts_ns;  // First row across all symbols and types.
  std::uint64_t
      dataset_hash;  // FNV-1a over the input bytes, for replay identity.
  static constexpr auto kMessageType =
      slipstream::frame::MessageType::ReplayReady;
  static constexpr std::uint16_t kBodySize = 16;
};

struct Start {
  std::uint64_t run_id;
  slipstream::TimestampNs first_csv_ts_ns;
  slipstream::TimestampNs start_at_unix_ns;
  static constexpr auto kMessageType =
      slipstream::frame::MessageType::ReplayStart;
  static constexpr std::uint16_t kBodySize = 24;
};

struct StartAck {
  std::uint64_t run_id;
  static constexpr auto kMessageType =
      slipstream::frame::MessageType::ReplayStartAck;
  static constexpr std::uint16_t kBodySize = 8;
};

}  // namespace synchronization

#endif  // SLIPSTREAM_REPLAY_CONTROL_H
