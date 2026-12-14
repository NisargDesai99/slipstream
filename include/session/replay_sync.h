#ifndef SLIPSTREAM_REPLAY_SYNC_H
#define SLIPSTREAM_REPLAY_SYNC_H

#include <session/framed_connection.h>

namespace slipstream::session {
inline constexpr auto kStartupTimeout = std::chrono::seconds{30};

class ReplayClock {
 public:
  explicit ReplayClock(const synchronization::Start& start);
  [[nodiscard]] std::chrono::steady_clock::time_point Deadline(
      TimestampNs timestamp) const;

 private:
  TimestampNs origin_;
  std::chrono::steady_clock::time_point start_;
};

synchronization::Start CoordinateStart(
    FramedConnection& md, FramedConnection& oe, std::uint64_t run_id,
    transport::TcpConnection::Deadline ready_deadline);

ReplayClock AwaitStart(FramedConnection& connection,
                       const synchronization::Ready& ready);
}  // namespace slipstream::session
#endif
