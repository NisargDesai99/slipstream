#include <slipstream/analytics/matching_engine.h>

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace slipstream {
void MatchingEngine::Validate(const Symbol& symbol, TimestampNs now,
                              std::uint64_t sequences) {
  if (symbol_ && symbol != *symbol_) {
    throw std::invalid_argument("Quote belongs to a different symbol");
  }
  if (last_timestamp_ && now < *last_timestamp_) {
    throw std::invalid_argument("Quote timestamps decrease");
  }
  if (sequence_ > std::numeric_limits<std::uint64_t>::max() - sequences) {
    throw std::overflow_error("Book sequence exhausted");
  }
  symbol_ = symbol;
  last_timestamp_ = now;
}

std::vector<MarketTrade> MatchingEngine::OnQuote(
    const market_data::Quote& quote) {
  std::vector<MarketTrade> trades;
  ApplyQuote(quote,
             {{}, [&](const MatchEvent& event) {
                if (const auto* trade = std::get_if<MarketTrade>(&event)) {
                  trades.push_back(*trade);
                }
              }});
  return trades;
}

void MatchingEngine::ApplyQuote(const market_data::Quote& quote,
                                const MatchHooks& hooks) {
  Validate(quote.symbol, quote.ts_ns, 2);
  OrderBook::Replace(book_.bids_, quote.bid_px, quote.bid_qty, ++sequence_);
  OrderBook::Replace(book_.asks_, quote.ask_px, quote.ask_qty, ++sequence_);
  Match(quote.ts_ns, hooks);
}

void MatchingEngine::Submit(const OrderIntent& order, TimestampNs now,
                            const MatchHooks& hooks) {
  const auto& trade = order.trade;
  if (!order.order_id || !trade.qty || orders_.contains(order.order_id) ||
      (trade.aggressor != market_data::Aggressor::Buy &&
       trade.aggressor != market_data::Aggressor::Sell)) {
    throw std::invalid_argument("Invalid or duplicate order");
  }
  Validate(trade.symbol, now, 1);
  orders_.emplace(order.order_id,
                  RestingOrder{order, trade.qty, 0, 0, ++sequence_});
  Match(now, hooks);
}

void MatchingEngine::Match(TimestampNs now, const MatchHooks& hooks) {
  if (last_timestamp_ && now < *last_timestamp_) {
    throw std::invalid_argument("Matching timestamps decrease");
  }
  last_timestamp_ = now;

  struct Candidate {
    Price price;
    Quantity quantity;
    std::uint64_t sequence;
    std::uint64_t order_id;
  };

  for (;;) {
    std::vector<Candidate> bids;
    std::vector<Candidate> asks;
    for (const auto& [px, level] : book_.bids_) {
      bids.push_back({px, level.remaining, level.sequence_num, 0});
    }
    for (const auto& [px, level] : book_.asks_) {
      asks.push_back({px, level.remaining, level.sequence_num, 0});
    }
    for (const auto& [id, order] : orders_) {
      if (!order.remaining) {
        continue;
      }
      auto& side = order.intent.trade.aggressor == market_data::Aggressor::Buy
                       ? bids
                       : asks;
      side.push_back(
          {order.intent.trade.px, order.remaining, order.sequence, id});
    }
    std::ranges::sort(bids, [](const auto& a, const auto& b) {
      return a.price != b.price ? a.price > b.price : a.sequence < b.sequence;
    });
    std::ranges::sort(asks, [](const auto& a, const auto& b) {
      return a.price != b.price ? a.price < b.price : a.sequence < b.sequence;
    });
    bool matched = false;
    for (const auto& bid : bids) {
      for (const auto& ask : asks) {
        if (bid.price < ask.price) {
          break;
        }
        if (bid.order_id && ask.order_id) {
          continue;  // No self-trades.
        }
        auto quantity = std::min(bid.quantity, ask.quantity);
        const auto price = bid.sequence < ask.sequence ? bid.price : ask.price;
        const auto own_id = bid.order_id ? bid.order_id : ask.order_id;
        if (own_id && hooks.fill_limit) {
          quantity = std::min(
              quantity, hooks.fill_limit(orders_.at(own_id), price, quantity));
        }
        if (!quantity) {
          continue;
        }
        auto consume = [quantity](auto& levels, Price px) {
          auto it = levels.find(px);
          it->second.remaining -= quantity;
          if (!it->second.remaining) {
            levels.erase(it);
          }
        };
        if (!bid.order_id) {
          consume(book_.bids_, bid.price);
        }
        if (!ask.order_id) {
          consume(book_.asks_, ask.price);
        }
        MatchEvent event;
        if (own_id) {
          auto& order = orders_.at(own_id);
          order.remaining -= quantity;
          order.filled += quantity;
          order.notional += Int128{price} * quantity;
          event = OwnFill{own_id,
                          now,
                          price,
                          quantity,
                          order.filled,
                          static_cast<Price>(order.notional / order.filled),
                          !order.remaining};
        } else {
          event = MarketTrade{*symbol_, now, price, quantity};
        }
        if (hooks.on_event) {
          hooks.on_event(event);
        }
        matched = true;
        break;
      }
      if (matched) {
        break;
      }
    }
    if (!matched) {
      return;
    }
  }
}
}  // namespace slipstream
