#ifndef SLIPSTREAM_INT128_H
#define SLIPSTREAM_INT128_H

#include <bit>
#include <cmath>
#include <compare>
#include <concepts>
#include <cstdint>
#include <limits>
#include <stdexcept>

namespace int128_detail {
// Unsigned words, most significant first. Helpers wrap modulo 2^128;
// the public types below check their respective numeric ranges.
struct Words {
  std::uint64_t hi = 0;
  std::uint64_t lo = 0;
  constexpr auto operator<=>(const Words&) const = default;
};

constexpr Words Add(Words a, Words b) {
  const auto lo = a.lo + b.lo;
  return {a.hi + b.hi + (lo < a.lo), lo};
}

constexpr Words Subtract(Words a, Words b) {
  return {a.hi - b.hi - (a.lo < b.lo), a.lo - b.lo};
}

constexpr Words Negate(Words a) { return Add({~a.hi, ~a.lo}, {0, 1}); }

constexpr bool Negative(Words a) { return (a.hi >> 63) != 0; }

// Exact 64 x 64 -> 128 product using 32-bit partial products.
constexpr Words Multiply64(std::uint64_t lhs, std::uint64_t rhs) {
  constexpr std::uint64_t kLow32Mask = 0xFFFF'FFFFULL;
  const auto lhs_low = lhs & kLow32Mask;
  const auto lhs_high = lhs >> 32;
  const auto rhs_low = rhs & kLow32Mask;
  const auto rhs_high = rhs >> 32;

  const auto low_low_product = lhs_low * rhs_low;
  const auto low_high_product = lhs_low * rhs_high;
  const auto high_low_product = lhs_high * rhs_low;
  const auto high_high_product = lhs_high * rhs_high;

  // Combine contributions to bits 32-63, retaining the carry into bit 64.
  const auto middle_sum = (low_low_product >> 32) +
                          (low_high_product & kLow32Mask) +
                          (high_low_product & kLow32Mask);
  const auto result_high = high_high_product + (low_high_product >> 32) +
                           (high_low_product >> 32) + (middle_sum >> 32);
  const auto result_low = (middle_sum << 32) | (low_low_product & kLow32Mask);
  return {result_high, result_low};
}

// Keep all three words so scaled products can be compared without narrowing.
struct WideProduct {
  std::uint64_t high;
  std::uint64_t middle;
  std::uint64_t low;
  constexpr auto operator<=>(const WideProduct&) const = default;
};

constexpr WideProduct MultiplyWide(Words value, std::uint64_t multiplier) {
  const auto low_word_product = Multiply64(value.lo, multiplier);
  const auto high_word_product = Multiply64(value.hi, multiplier);
  const auto middle = low_word_product.hi + high_word_product.lo;
  const auto carry = middle < low_word_product.hi;
  return {high_word_product.hi + carry, middle, low_word_product.lo};
}

constexpr Words Multiply(Words value, std::uint64_t multiplier) {
  const auto product = MultiplyWide(value, multiplier);
  if (product.high) {
    throw std::overflow_error("128-bit multiplication overflow");
  }
  return {product.middle, product.low};
}

struct Division {
  Words quotient;
  std::uint64_t remainder;
};

// Binary long division. Carry preserves the 65th remainder bit when the
// divisor exceeds 2^63; subtraction then leaves a 64-bit remainder.
constexpr Division Divide(Words a, std::uint64_t divisor) {
  if (!divisor) {
    throw std::domain_error("128-bit division by zero");
  }
  Words quotient;
  std::uint64_t remainder = 0;
  for (int bit = 127; bit >= 0; --bit) {
    const auto incoming =
        bit >= 64 ? (a.hi >> (bit - 64)) & 1 : (a.lo >> bit) & 1;
    const bool carry = (remainder >> 63) != 0;
    remainder = (remainder << 1) | incoming;
    if (carry || remainder >= divisor) {
      remainder -= divisor;
      if (bit >= 64) {
        quotient.hi |= std::uint64_t{1} << (bit - 64);
      } else {
        quotient.lo |= std::uint64_t{1} << bit;
      }
    }
  }
  return {quotient, remainder};
}

inline long double ToLongDouble(Words a) {
  return std::ldexp(static_cast<long double>(a.hi), 64) +
         static_cast<long double>(a.lo);
}

}  // namespace int128_detail

// Signed two's-complement range: [-2^127, 2^127 - 1]. All arithmetic is
// checked; compound assignment leaves its operand unchanged on overflow.
// Multiplication/division take unsigned 64-bit quantities. Division truncates
// toward zero, including for negative prices. No compiler 128-bit types used.
class Int128 {
 public:
  constexpr Int128() = default;

  template <std::integral T>
    requires(sizeof(T) <= sizeof(std::uint64_t))
  constexpr Int128(T value) {
    if constexpr (std::signed_integral<T>) {
      words_.hi = value < 0 ? std::numeric_limits<std::uint64_t>::max() : 0;
    }
    words_.lo = static_cast<std::uint64_t>(value);
  }

  // Raw two's-complement words, useful for constants and serialization.
  static constexpr Int128 FromWords(std::uint64_t hi, std::uint64_t lo) {
    Int128 value;
    value.words_ = {hi, lo};
    return value;
  }

  constexpr std::uint64_t high() const { return words_.hi; }

  constexpr std::uint64_t low() const { return words_.lo; }

  constexpr bool negative() const { return int128_detail::Negative(words_); }

  constexpr bool operator==(const Int128&) const = default;

  constexpr std::strong_ordering operator<=>(const Int128& other) const {
    if (negative() != other.negative()) {
      return negative() ? std::strong_ordering::less
                        : std::strong_ordering::greater;
    }
    return words_ <=> other.words_;
  }

  constexpr Int128 operator+(Int128 other) const {
    const auto result = int128_detail::Add(words_, other.words_);
    if (negative() == other.negative() &&
        negative() != int128_detail::Negative(result)) {
      throw std::overflow_error("Int128 addition overflow");
    }
    return FromWords(result.hi, result.lo);
  }

  constexpr Int128 operator-(Int128 other) const {
    const auto result = int128_detail::Subtract(words_, other.words_);
    if (negative() != other.negative() &&
        negative() != int128_detail::Negative(result)) {
      throw std::overflow_error("Int128 subtraction overflow");
    }
    return FromWords(result.hi, result.lo);
  }

  constexpr Int128 operator-() const {
    const auto result = int128_detail::Negate(words_);
    if (negative() && int128_detail::Negative(result)) {
      throw std::overflow_error("Int128 negation overflow");
    }
    return FromWords(result.hi, result.lo);
  }

  constexpr Int128 operator*(std::uint64_t other) const {
    return FromMagnitude(int128_detail::Multiply(Magnitude(), other),
                         negative());
  }

  // Compare lhs * lhs_factor with rhs * rhs_factor even when the products
  // would overflow Int128. A zero factor always gives a nonnegative result.
  static constexpr std::strong_ordering CompareProducts(
      Int128 lhs, std::uint64_t lhs_factor, Int128 rhs,
      std::uint64_t rhs_factor) {
    const bool lhs_negative = lhs.negative() && lhs_factor != 0;
    const bool rhs_negative = rhs.negative() && rhs_factor != 0;
    if (lhs_negative != rhs_negative) {
      return lhs_negative ? std::strong_ordering::less
                          : std::strong_ordering::greater;
    }

    const auto left = int128_detail::MultiplyWide(lhs.Magnitude(), lhs_factor);
    const auto right = int128_detail::MultiplyWide(rhs.Magnitude(), rhs_factor);
    return lhs_negative ? right <=> left : left <=> right;
  }

  constexpr Int128 operator/(std::uint64_t divisor) const {
    return FromMagnitude(int128_detail::Divide(Magnitude(), divisor).quotient,
                         negative());
  }

  constexpr Int128& operator+=(Int128 other) { return *this = *this + other; }

  constexpr Int128& operator-=(Int128 other) { return *this = *this - other; }

  constexpr Int128& operator++() { return *this += 1; }

  constexpr Int128 operator++(int) {
    auto old = *this;
    ++*this;
    return old;
  }

  constexpr Int128& operator--() { return *this -= 1; }

  constexpr Int128 operator--(int) {
    auto old = *this;
    --*this;
    return old;
  }

  constexpr explicit operator std::int64_t() const {
    const auto sign_extension =
        (words_.lo >> 63) ? std::numeric_limits<std::uint64_t>::max() : 0;
    if (words_.hi != sign_extension) {
      throw std::overflow_error("Int128 does not fit int64_t");
    }
    return std::bit_cast<std::int64_t>(words_.lo);
  }

  explicit operator long double() const {
    const auto value = int128_detail::ToLongDouble(Magnitude());
    return negative() ? -value : value;
  }

 private:
  int128_detail::Words words_;

  constexpr int128_detail::Words Magnitude() const {
    return negative() ? int128_detail::Negate(words_) : words_;
  }

  static constexpr Int128 FromMagnitude(int128_detail::Words magnitude,
                                        bool neg) {
    constexpr int128_detail::Words sign_bit{std::uint64_t{1} << 63, 0};
    if (neg ? magnitude > sign_bit : magnitude >= sign_bit) {
      throw std::overflow_error("Int128 result out of range");
    }

    const auto bits = neg ? int128_detail::Negate(magnitude) : magnitude;
    return FromWords(bits.hi, bits.lo);
  }
};

#endif  // SLIPSTREAM_INT128_H
