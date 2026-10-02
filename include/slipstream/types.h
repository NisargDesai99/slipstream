#ifndef SLIPSTREAM_TYPES_H
#define SLIPSTREAM_TYPES_H

#include <array>
#include <cstddef>
#include <cstdint>

namespace slipstream {
inline constexpr std::size_t kSymbolSize = 12;

// ASCII symbol with \0 padding when size < kSymbolSize
using Symbol = std::array<char, kSymbolSize>;

// Fixed point price: 1 = 0.0001
using Price = std::int64_t;
inline constexpr Price kPriceScale = 10'000;

// Quantity in the units supplied by the feed
using Quantity = std::uint32_t;

// Nanoseconds since UNIX epoch
using TimestampNs = std::uint64_t;

}  // namespace slipstream

#endif  // SLIPSTREAM_TYPES_H
