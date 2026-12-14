#ifndef SLIPSTREAM_ORDER_BOOK_H
#define SLIPSTREAM_ORDER_BOOK_H

#include <slipstream/types.h>

#include <cstdint>
#include <functional>
#include <map>

namespace slipstream {

struct PriceLevel {
  Quantity remaining;
  std::uint64_t sequence_num;
};

class OrderBook {
 public:
  // begin() should hold best price on either side
  using Bids = std::map<Price, PriceLevel, std::greater<>>;
  using Asks = std::map<Price, PriceLevel>;

  const Bids& bids() const noexcept { return bids_; }

  const Asks& asks() const noexcept { return asks_; }

 private:
  friend class MatchingEngine;

  template <typename Levels>
  static void Replace(Levels& levels, Price price, Quantity quantity,
                      std::uint64_t sequence) {
    if (quantity == 0) {
      levels.erase(price);
      return;
    }

    // Assign, not add. Also resets arrival priority.
    levels.insert_or_assign(price, PriceLevel{quantity, sequence});
  }

  Bids bids_;
  Asks asks_;
};

}  // namespace slipstream

#endif  // SLIPSTREAM_ORDER_BOOK_H
