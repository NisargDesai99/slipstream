#include <session/replay_sync.h>

#include <iostream>
#include <limits>

namespace slipstream::session {
ReplayClock::ReplayClock(const synchronization::Start& start)
    : origin_{start.first_csv_ts_ns} {
  using namespace std::chrono;
  if (start.start_at_unix_ns >
      static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
    throw std::runtime_error("Replay start timestamp exceeds clock range");
  }
  const auto wall_now = system_clock::now();
  const auto steady_now = steady_clock::now();
  const auto wall_start = sys_time<nanoseconds>{
      nanoseconds{static_cast<std::int64_t>(start.start_at_unix_ns)}};
  const auto delay = wall_start - wall_now;
  if (delay <= decltype(delay)::zero() || delay > kStartupTimeout) {
    throw std::runtime_error("Replay start is late or too far in the future");
  }
  start_ = steady_now + duration_cast<steady_clock::duration>(delay);
}

std::chrono::steady_clock::time_point ReplayClock::Deadline(
    TimestampNs timestamp) const {
  using namespace std::chrono;
  if (timestamp < origin_ ||
      timestamp - origin_ > static_cast<std::uint64_t>(
                                duration_cast<nanoseconds>(
                                    steady_clock::time_point::max() - start_)
                                    .count())) {
    throw std::runtime_error("Replay timestamp is outside clock range");
  }
  return start_ + duration_cast<steady_clock::duration>(nanoseconds{
                      static_cast<std::int64_t>(timestamp - origin_)});
}

synchronization::Start CoordinateStart(
    FramedConnection& md, FramedConnection& oe, std::uint64_t run_id,
    transport::TcpConnection::Deadline ready_deadline) {
  using namespace std::chrono;
  const auto md_ready = md.ReadFrame<synchronization::Ready>(ready_deadline);
  const auto oe_ready = oe.ReadFrame<synchronization::Ready>(ready_deadline);
  if (md_ready.first_csv_ts_ns != oe_ready.first_csv_ts_ns ||
      md_ready.dataset_hash != oe_ready.dataset_hash) {
    throw std::runtime_error(
        "Clients disagree on CSV identity or replay origin");
  }
  const auto wall_now = system_clock::now();
  const auto steady_now = steady_clock::now();
  const auto start_at = wall_now + seconds{1};
  const auto ack_deadline = steady_now + milliseconds{750};
  const synchronization::Start start{
      run_id, md_ready.first_csv_ts_ns,
      static_cast<TimestampNs>(
          duration_cast<nanoseconds>(start_at.time_since_epoch()).count())};
  md.WriteFrame(start, ack_deadline);
  oe.WriteFrame(start, ack_deadline);
  const auto md_ack = md.ReadFrame<synchronization::StartAck>(ack_deadline);
  const auto oe_ack = oe.ReadFrame<synchronization::StartAck>(ack_deadline);
  if (md_ack.run_id != run_id || oe_ack.run_id != run_id) {
    throw std::runtime_error("Unexpected replay acknowledgment");
  }
  std::cout << "Replay ready, run=" << run_id
            << " origin_ns=" << start.first_csv_ts_ns
            << " start_at_unix_ns=" << start.start_at_unix_ns << std::endl;
  return start;
}

ReplayClock AwaitStart(FramedConnection& connection,
                       const synchronization::Ready& ready) {
  const auto deadline = std::chrono::steady_clock::now() + kStartupTimeout;
  connection.WriteFrame(ready, deadline);

  const auto start = connection.ReadFrame<synchronization::Start>(deadline);
  if (start.first_csv_ts_ns != ready.first_csv_ts_ns) {
    throw std::runtime_error("Server supplied a different replay origin");
  }

  ReplayClock clock{start};
  connection.WriteFrame(synchronization::StartAck{start.run_id},
                        clock.Deadline(start.first_csv_ts_ns));
  return clock;
}
}  // namespace slipstream::session
