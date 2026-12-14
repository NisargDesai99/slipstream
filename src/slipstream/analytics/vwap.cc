#include <slipstream/analytics/vwap.h>

#include <limits>
#include <stdexcept>

namespace slipstream::analytics {

Vwap::Vwap(TimestampNs window_ns) : window_(window_ns) {
  if (!window_) {
    throw std::invalid_argument("VWAP window must be positive");
  }
}

void Vwap::Advance(TimestampNs now) {
  if (now_ && now < *now_) {
    throw std::invalid_argument("VWAP timestamps decrease");
  }

  now_ = now;

  // The window includes its lower boundary; expire strictly older prints.
  while (!prints_.empty() && now - prints_.front().ts > window_) {
    const auto print = prints_.front();
    quantity_ -= print.qty;
    notional_ -= Int128{print.px} * print.qty;
    prints_.pop_front();
  }
}

void Vwap::Add(TimestampNs now, Price price, Quantity quantity) {
  Advance(now);
  if (!quantity) {
    return;
  }
  if (quantity_ > std::numeric_limits<std::uint64_t>::max() - quantity) {
    throw std::overflow_error("VWAP quantity overflow");
  }

  prints_.push_back({now, price, quantity});
  quantity_ += quantity;
  notional_ += Int128{price} * quantity;
}

std::optional<VwapSnapshot> Vwap::snapshot() const {
  if (!quantity_) {
    return std::nullopt;
  }

  return VwapSnapshot{notional_, quantity_};
}

std::optional<long double> Vwap::value() const {
  const auto current = snapshot();
  if (!current) {
    return std::nullopt;
  }

  return static_cast<long double>(current->notional) /
         static_cast<long double>(current->quantity);
}

}  // namespace slipstream::analytics
