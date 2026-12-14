#include <gtest/gtest.h>
#include <session/replay_sync.h>
#include <slipstream/codec/decoder.h>
#include <slipstream/codec/encoder.h>

#include <array>
#include <limits>

namespace {
template <typename T>
T RoundTrip(const T& input) {
  std::array<std::byte, 4 + T::kBodySize> bytes{};
  EXPECT_TRUE(slipstream::encoder::Encode(input, bytes));
  T output{};
  EXPECT_TRUE(slipstream::decoder::Decode(bytes, output));
  return output;
}

TEST(ReplaySync, ControlMessagesRoundTrip) {
  EXPECT_EQ(RoundTrip(synchronization::Progress{123456}).next_ts_ns, 123456u);
  const auto ready =
      RoundTrip(synchronization::Ready{1234, 0xfedcba9876543210ULL});
  EXPECT_EQ(ready.first_csv_ts_ns, 1234);
  EXPECT_EQ(ready.dataset_hash, 0xfedcba9876543210ULL);
  const auto start = RoundTrip(synchronization::Start{42, 1234, 9999999});
  EXPECT_EQ(start.run_id, 42);
  EXPECT_EQ(start.first_csv_ts_ns, 1234);
  EXPECT_EQ(start.start_at_unix_ns, 9999999);
  EXPECT_EQ(RoundTrip(synchronization::StartAck{42}).run_id, 42);
}

TEST(ReplaySync, ProgressRejectsMalformedHeaders) {
  std::array<std::byte, 12> bytes{};
  ASSERT_TRUE(
      slipstream::encoder::Encode(synchronization::Progress{100}, bytes));
  EXPECT_EQ(bytes[2], std::byte{23});
  synchronization::Progress progress{};
  bytes[0] = std::byte{9};
  EXPECT_EQ(slipstream::decoder::Decode(bytes, progress).error(),
            slipstream::decoder::DecodeError::InvalidBodySize);
  bytes[0] = std::byte{8};
  bytes[2] = std::byte{22};
  EXPECT_EQ(slipstream::decoder::Decode(bytes, progress).error(),
            slipstream::decoder::DecodeError::InvalidMessageType);
}

TEST(ReplaySync, RejectsMalformedControlHeader) {
  std::array<std::byte, 20> bytes{};
  ASSERT_TRUE(
      slipstream::encoder::Encode(synchronization::Ready{10, 20}, bytes));
  EXPECT_EQ(bytes[0], std::byte{16});
  EXPECT_EQ(bytes[2], std::byte{20});
  synchronization::Ready output{};
  bytes[3] = std::byte{2};
  EXPECT_EQ(slipstream::decoder::Decode(bytes, output).error(),
            slipstream::decoder::DecodeError::UnsupportedVersion);
  bytes[3] = std::byte{1};
  bytes[2] = std::byte{21};
  EXPECT_EQ(slipstream::decoder::Decode(bytes, output).error(),
            slipstream::decoder::DecodeError::InvalidMessageType);
  bytes[2] = std::byte{20};
  bytes[0] = std::byte{15};
  EXPECT_EQ(slipstream::decoder::Decode(bytes, output).error(),
            slipstream::decoder::DecodeError::InvalidBodySize);
  const std::span<const std::byte> truncated{bytes.data(), 19};
  EXPECT_EQ(slipstream::decoder::Decode(truncated, output).error(),
            slipstream::decoder::DecodeError::UnexpectedMessageSize);
}

TEST(ReplaySync, DeadlinesPreserveOffsetsAndRejectInvalidTimes) {
  using namespace std::chrono;
  const auto future = static_cast<std::uint64_t>(
      duration_cast<nanoseconds>(
          (system_clock::now() + seconds{1}).time_since_epoch())
          .count());
  slipstream::session::ReplayClock clock{
      synchronization::Start{1, 1000, future}};
  EXPECT_EQ(clock.Deadline(187001000) - clock.Deadline(1000),
            milliseconds{187});
  EXPECT_THROW((void)clock.Deadline(999), std::runtime_error);
  EXPECT_THROW((void)clock.Deadline(std::numeric_limits<std::uint64_t>::max()),
               std::runtime_error);
  EXPECT_THROW(
      (slipstream::session::ReplayClock{synchronization::Start{1, 0, 1}}),
      std::runtime_error);
}

TEST(ReplaySync, ExecutionReportRoundTrip) {
  using namespace slipstream;
  order_entry::ExecReport report{42, 1000, 1, 25, 1012600, 0};
  std::array<std::byte, 34> bytes{};
  ASSERT_TRUE(encoder::Encode(report, bytes));
  order_entry::OrderEntryMessage output;
  ASSERT_TRUE(decoder::Decode(bytes, output));
  const auto& decoded = std::get<order_entry::ExecReport>(output);
  EXPECT_EQ(decoded.client_order_id, 42);
  EXPECT_EQ(decoded.ts_ns, 1000);
  EXPECT_EQ(decoded.status, 1);
  EXPECT_EQ(decoded.filled_qty, 25);
  EXPECT_EQ(decoded.avg_px, 1012600);
  EXPECT_EQ(decoded.reason_code, 0);
}
}  // namespace
