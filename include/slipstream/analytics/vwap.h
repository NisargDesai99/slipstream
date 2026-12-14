#ifndef SLIPSTREAM_ANALYTICS_VWAP_H
#define SLIPSTREAM_ANALYTICS_VWAP_H

#include <slipstream/types.h>
#include <utils/int128.h>

#include <deque>
#include <optional>

namespace slipstream::analytics {

// An exact price in ticks, represented as notional / quantity.
struct VwapSnapshot {
  Int128 notional;
  std::uint64_t quantity;
};

class Vwap {
 public:
  explicit Vwap(TimestampNs window_ns);
  void Advance(TimestampNs now);
  void Add(TimestampNs now, Price price, Quantity quantity);
  [[nodiscard]] std::optional<VwapSnapshot> snapshot() const;
  // Approximate value used only by reporting and slippage analytics.
  [[nodiscard]] std::optional<long double> value() const;

  [[nodiscard]] std::uint64_t quantity() const { return quantity_; }

  [[nodiscard]] Int128 notional() const { return notional_; }

 private:
  struct Print {
    TimestampNs ts;
    Price px;
    Quantity qty;
  };

  TimestampNs window_;
  std::optional<TimestampNs> now_;
  std::deque<Print> prints_;
  std::uint64_t quantity_ = 0;
  Int128 notional_ = 0;
};

}  // namespace slipstream::analytics

#endif  // SLIPSTREAM_ANALYTICS_VWAP_H
