#include <gtest/gtest.h>
#include <utils/int128.h>

#include <limits>
#include <random>

namespace {
constexpr auto kMax64 = std::numeric_limits<std::uint64_t>::max();
constexpr auto kMin64 = std::numeric_limits<std::int64_t>::min();
constexpr auto kSignedMax64 = std::numeric_limits<std::int64_t>::max();
constexpr auto kSign = std::uint64_t{1} << 63;
constexpr auto kSignedMax = Int128::FromWords(kSign - 1, kMax64);
constexpr auto kSignedMin = Int128::FromWords(kSign, 0);
static_assert(sizeof(Int128) == 16);
static_assert(Int128{-7} / 3 == -2);
static_assert(Int128{kMax64} + 1 == Int128::FromWords(1, 0));

TEST(Int128, ConstructsAndComparesSignedValues) {
  EXPECT_EQ(Int128{}, 0);
  EXPECT_EQ(Int128{-1}, Int128::FromWords(kMax64, kMax64));
  EXPECT_EQ(Int128{kMin64}, Int128::FromWords(kMax64, kSign));
  EXPECT_EQ(Int128{kMax64}, Int128::FromWords(0, kMax64));
  EXPECT_LT(kSignedMin, -1);
  EXPECT_LT(Int128{-2}, -1);
  EXPECT_LT(Int128{-1}, 0);
  EXPECT_GT(Int128{kMax64}, kSignedMax64);
  EXPECT_EQ(static_cast<std::int64_t>(Int128{kMin64}), kMin64);
  EXPECT_EQ(static_cast<std::int64_t>(Int128{kSignedMax64}), kSignedMax64);
}

TEST(Int128, SupportsParticipationAndSessionVolumeBeyond64Bits) {
  const auto session_volume = Int128{kMax64} + kMax64;
  EXPECT_EQ(session_volume, Int128::FromWords(1, kMax64 - 1));

  // Execution and reservation counters are uint64_t; order size is uint32_t.
  // Their sum and the billionths-scale cap products must remain exact.
  const auto max_order_size = std::numeric_limits<std::uint32_t>::max();
  const auto committed = session_volume + max_order_size;
  EXPECT_EQ(committed, Int128::FromWords(2, max_order_size - 2));
  EXPECT_EQ((committed * 1'000'000'000) / 1'000'000'000, committed);
  EXPECT_EQ(Int128{kMax64} * 1'000'000'000,
            Int128::FromWords(999'999'999, kMax64 - 999'999'999));
  EXPECT_GT(committed * 1'000'000'000, Int128{kMax64} * 1'000'000'000);
}

TEST(Int128, AddsSubtractsAndPreservesOperandsOnOverflow) {
  EXPECT_EQ(Int128{kMax64} + 1, Int128::FromWords(1, 0));
  EXPECT_EQ(Int128{-5} + 7, 2);
  EXPECT_EQ(Int128{-5} - 7, -12);
  EXPECT_EQ(kSignedMin - kSignedMin, 0);
  EXPECT_EQ(kSignedMax + kSignedMin, -1);
  EXPECT_THROW(kSignedMax + 1, std::overflow_error);
  EXPECT_THROW(kSignedMin - 1, std::overflow_error);
  EXPECT_THROW(kSignedMax - Int128{-1}, std::overflow_error);
  EXPECT_THROW(kSignedMin + Int128{-1}, std::overflow_error);
  auto value = kSignedMax;
  EXPECT_THROW(value += 1, std::overflow_error);
  EXPECT_EQ(value, kSignedMax);
  value = kSignedMin;
  EXPECT_THROW(value -= 1, std::overflow_error);
  EXPECT_EQ(value, kSignedMin);
}

TEST(Int128, NegatesAndIncrementsWithCorrectBoundaries) {
  EXPECT_EQ(-Int128{0}, 0);
  EXPECT_EQ(-Int128{-42}, 42);
  EXPECT_EQ(-Int128{kMin64}, Int128::FromWords(0, kSign));
  EXPECT_THROW(-kSignedMin, std::overflow_error);
  auto value = Int128{-1};
  EXPECT_EQ(value++, -1);
  EXPECT_EQ(++value, 1);
  EXPECT_EQ(value--, 1);
  EXPECT_EQ(--value, -1);
  value = kSignedMax;
  EXPECT_THROW(++value, std::overflow_error);
  EXPECT_EQ(value, kSignedMax);
  value = kSignedMin;
  EXPECT_THROW(--value, std::overflow_error);
  EXPECT_EQ(value, kSignedMin);
}

TEST(Int128, MultipliesSignedMagnitudesIncludingMinimum) {
  EXPECT_EQ(Int128{-7} * 9, -63);
  EXPECT_EQ(Int128{kMin64} * kMax64, Int128::FromWords(kSign, kSign));
  EXPECT_EQ(Int128::FromWords(kMax64, 0) * kSign, kSignedMin);
  EXPECT_EQ(kSignedMin * 0, 0);
  EXPECT_EQ(kSignedMin * 1, kSignedMin);
  EXPECT_THROW(kSignedMin * 2, std::overflow_error);
  EXPECT_THROW(kSignedMax * 2, std::overflow_error);
  EXPECT_THROW(Int128::FromWords(1, 0) * kSign, std::overflow_error);
}

TEST(Int128, ComparesFullProductsWithoutNarrowing) {
  EXPECT_TRUE(
      Int128::CompareProducts(kSignedMax, kMax64, kSignedMax - 1, kMax64) > 0);
  EXPECT_TRUE(
      Int128::CompareProducts(kSignedMin, kMax64, kSignedMin + 1, kMax64) < 0);
  EXPECT_TRUE(Int128::CompareProducts(kSignedMin, 0, 0, kMax64) == 0);
  EXPECT_TRUE(Int128::CompareProducts(-1, 1, 0, 1) < 0);
  EXPECT_TRUE(
      Int128::CompareProducts(
          kSignedMin, 2, Int128::FromWords(0xc000'0000'0000'0000, 0), 4) == 0);
  // The middle word wraps and carries into the high word.
  EXPECT_TRUE(Int128::CompareProducts(Int128::FromWords(1, kMax64), kMax64,
                                      Int128::FromWords(1, 0), kMax64) > 0);
}

TEST(Int128, DividesExactlyAndTruncatesTowardZero) {
  EXPECT_EQ(Int128{-7} / 3, -2);
  EXPECT_EQ(Int128{7} / 3, 2);
  EXPECT_EQ(Int128{-1} / kMax64, 0);
  EXPECT_EQ(kSignedMin / 1, kSignedMin);
  EXPECT_EQ(kSignedMin / kSign, Int128::FromWords(kMax64, 0));
  EXPECT_EQ((Int128{kMin64} * kMax64) / kMax64, Int128{kMin64});
  EXPECT_THROW(Int128{1} / 0, std::domain_error);
}

TEST(Int128, ChecksNarrowingAndConvertsFloatingPoint) {
  EXPECT_THROW((void)static_cast<std::int64_t>(Int128{kMax64}),
               std::overflow_error);
  EXPECT_THROW((void)static_cast<std::int64_t>(Int128{kMin64} - 1),
               std::overflow_error);
  EXPECT_THROW((void)static_cast<std::int64_t>(kSignedMin),
               std::overflow_error);
  EXPECT_THROW((void)static_cast<std::int64_t>(kSignedMax),
               std::overflow_error);
  EXPECT_EQ(static_cast<long double>(Int128{-123}), -123.0L);
  EXPECT_EQ(static_cast<long double>(Int128::FromWords(1, 0)),
            std::ldexp(1.0L, 64));
  EXPECT_EQ(static_cast<long double>(kSignedMin), -std::ldexp(1.0L, 127));
}

// Compiler wide integers are an independent oracle in tests only. The
// production header and boundary tests above do not depend on this extension.
#if defined(__SIZEOF_INT128__)
using NativeSigned = __int128_t;

NativeSigned Native(Int128 value) {
  const auto signed_high = std::bit_cast<std::int64_t>(value.high());
  return static_cast<NativeSigned>(signed_high) * (NativeSigned{1} << 64) +
         value.low();
}

void ExpectBits(Int128 actual, NativeSigned expected) {
  EXPECT_EQ(actual.high(), static_cast<std::uint64_t>(expected >> 64));
  EXPECT_EQ(actual.low(), static_cast<std::uint64_t>(expected));
}

TEST(Int128, RandomizedSignedArithmeticMatchesNativeOracle) {
  std::mt19937_64 rng{0x5128};
  for (int i = 0; i < 4000; ++i) {
    SCOPED_TRACE(i);
    const auto a = Int128::FromWords(rng(), rng());
    const auto b = Int128::FromWords(rng(), rng());
    const auto na = Native(a);
    const auto nb = Native(b);
    NativeSigned expected;
    EXPECT_EQ(a < b, na < nb);
    if (__builtin_add_overflow(na, nb, &expected)) {
      EXPECT_THROW(a + b, std::overflow_error);
    } else {
      ExpectBits(a + b, expected);
    }
    if (__builtin_sub_overflow(na, nb, &expected)) {
      EXPECT_THROW(a - b, std::overflow_error);
    } else {
      ExpectBits(a - b, expected);
    }
    const auto factor = rng();
    if (__builtin_mul_overflow(na, static_cast<NativeSigned>(factor),
                               &expected)) {
      EXPECT_THROW(a * factor, std::overflow_error);
    } else {
      ExpectBits(a * factor, expected);
    }
    const auto price = std::bit_cast<std::int64_t>(rng());
    ExpectBits(Int128{price} * factor,
               static_cast<NativeSigned>(price) * factor);
    const auto divisor = rng() | 1;
    ExpectBits(a / divisor, na / static_cast<NativeSigned>(divisor));
    const auto floating = static_cast<long double>(na);
    EXPECT_LE(
        std::fabs(static_cast<long double>(a) - floating),
        std::fabs(floating) * std::numeric_limits<long double>::epsilon() * 2);
  }
}
#endif
}  // namespace
