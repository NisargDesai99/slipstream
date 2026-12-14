#include <slipstream/execution_thresholds.h>

#include <limits>
#include <optional>

namespace slipstream {
namespace {

// Scale is a power of ten. Reject any digit that would require rounding.
std::optional<std::uint64_t> ParseDecimal(std::string_view text,
                                          std::uint64_t scale,
                                          std::uint64_t maximum) {
  if (text.starts_with('+')) {
    text.remove_prefix(1);
  }

  bool has_digit = false;
  bool fractional = false;
  std::uint64_t value = 0;
  for (const char character : text) {
    if (character == '.' && !fractional) {
      fractional = true;
      continue;
    }
    if (character < '0' || character > '9') {
      return std::nullopt;
    }

    has_digit = true;
    const auto digit = static_cast<std::uint64_t>(character - '0');
    if (fractional) {
      if (scale == 1) {
        if (digit != 0) {
          return std::nullopt;
        }
        continue;
      }
      scale /= 10;
    }

    if (value > (maximum - digit) / 10) {
      return std::nullopt;
    }
    value = value * 10 + digit;
  }

  if (!has_digit || value > maximum / scale) {
    return std::nullopt;
  }
  return value * scale;
}

std::string FormatDecimal(std::uint64_t value, std::uint64_t scale) {
  auto text = std::to_string(value / scale);
  auto remainder = value % scale;
  if (remainder != 0) {
    text += '.';
    while (remainder != 0) {
      scale /= 10;
      text += static_cast<char>('0' + remainder / scale);
      remainder %= scale;
    }
  }
  return text;
}

}  // namespace

std::expected<ExecutionThresholds, std::string> ExecutionThresholds::Parse(
    std::string_view participation_cap, std::string_view band_bps) {
  const auto cap =
      ParseDecimal(participation_cap, kParticipationScale, kParticipationScale);
  if (!cap) {
    return std::unexpected(
        "--participation-cap must be a decimal in [0, 1] with at most 9 "
        "decimal places");
  }

  // Reserve headroom for the sell multiplier (one plus the band).
  constexpr auto kMaxBand =
      std::numeric_limits<std::uint64_t>::max() - kMicroBpsPerUnit;
  const auto band = ParseDecimal(band_bps, kMicroBpsPerBps, kMaxBand);
  if (!band) {
    return std::unexpected(
        "--band-bps must be a representable nonnegative decimal with at most 6 "
        "decimal places");
  }

  return ExecutionThresholds{*cap, *band};
}

std::string ExecutionThresholds::ParticipationText() const {
  return FormatDecimal(participation_ppb_, kParticipationScale);
}

std::string ExecutionThresholds::BandBpsText() const {
  return FormatDecimal(band_micro_bps_, kMicroBpsPerBps);
}

}  // namespace slipstream
