#ifndef SLIPSTREAM_MATCHING_ENGINE_H
#define SLIPSTREAM_MATCHING_ENGINE_H

#include <slipstream/analytics/order_book.h>
#include <slipstream/market_data.h>
#include <slipstream/types.h>
#include <utils/int128.h>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <variant>
#include <vector>

namespace slipstream {

struct MarketTrade {
  Symbol symbol;
  TimestampNs ts_ns;
  Price px;
  Quantity qty;
};

struct OrderIntent {
  std::uint64_t order_id;
  market_data::Trade trade;
};

struct RestingOrder {
  OrderIntent intent;
  Quantity remaining;
  Quantity filled;
  Int128 notional;
  std::uint64_t sequence;
};

struct OwnFill {
  std::uint64_t order_id;
  TimestampNs ts_ns;
  Price px;
  Quantity qty;
  Quantity cumulative_qty;
  Price average_px;
  bool complete;
};

using MatchEvent = std::variant<MarketTrade, OwnFill>;

struct MatchHooks {
  std::function<Quantity(const RestingOrder&, Price, Quantity)> fill_limit;
  std::function<void(const MatchEvent&)> on_event;
};

class MatchingEngine {
 public:
  std::vector<MarketTrade> OnQuote(const market_data::Quote& quote);
  void ApplyQuote(const market_data::Quote& quote, const MatchHooks& hooks);
  void Submit(const OrderIntent& order, TimestampNs now,
              const MatchHooks& hooks);
  void Match(TimestampNs now, const MatchHooks& hooks);

  [[nodiscard]] const auto& orders() const noexcept { return orders_; }

  [[nodiscard]] const OrderBook& book() const noexcept { return book_; }

 private:
  OrderBook book_;
  std::optional<Symbol> symbol_;
  std::optional<TimestampNs> last_timestamp_;
  std::uint64_t sequence_ = 0;
  std::map<std::uint64_t, RestingOrder> orders_;
  void Validate(const Symbol& symbol, TimestampNs now, std::uint64_t sequences);
};

}  // namespace slipstream

#endif  // SLIPSTREAM_MATCHING_ENGINE_H
