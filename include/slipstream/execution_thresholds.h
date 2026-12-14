#ifndef SLIPSTREAM_EXECUTION_THRESHOLDS_H_
#define SLIPSTREAM_EXECUTION_THRESHOLDS_H_

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace slipstream {

// Parse once at startup so the session and engine share the same exact units.
class ExecutionThresholds {
 public:
  static constexpr std::uint64_t kParticipationScale = 1'000'000'000;
  static constexpr std::uint64_t kMicroBpsPerBps = 1'000'000;
  static constexpr std::uint64_t kMicroBpsPerUnit = 10'000 * kMicroBpsPerBps;

  static std::expected<ExecutionThresholds, std::string> Parse(
      std::string_view participation_cap, std::string_view band_bps);

  std::uint64_t participation_ppb() const { return participation_ppb_; }

  std::uint64_t band_micro_bps() const { return band_micro_bps_; }

  std::string ParticipationText() const;
  std::string BandBpsText() const;

 private:
  ExecutionThresholds(std::uint64_t participation_ppb,
                      std::uint64_t band_micro_bps)
      : participation_ppb_(participation_ppb),
        band_micro_bps_(band_micro_bps) {}

  std::uint64_t participation_ppb_;
  std::uint64_t band_micro_bps_;
};

}  // namespace slipstream

#endif  // SLIPSTREAM_EXECUTION_THRESHOLDS_H_
