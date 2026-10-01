#ifndef SLIPSTREAM_WIRE_MARKET_DATA_H
#define SLIPSTREAM_WIRE_MARKET_DATA_H

#include <slipstream/wire/shared.h>

#include <array>
#include <cstddef>
#include <iostream>
#include <variant>

namespace slipstream::market_data {

inline constexpr std::size_t kSymbolSize = 12;
using Symbol = std::array<char, kSymbolSize>;

struct Quote {
  Symbol symbol;
  std::uint64_t ts_ns;
  std::uint32_t bid_qty;
  std::int64_t bid_px;
  std::uint32_t ask_qty;
  std::int64_t ask_px;
  static constexpr std::size_t kBodySize = 44;
  static constexpr shared::MessageType kMessageType =
      shared::MessageType::Quote;
};

struct Trade {
  Symbol symbol;
  std::uint64_t ts_ns;
  std::uint32_t qty;
  std::int64_t px;
  char aggressor;
  std::int64_t id;
  static constexpr std::size_t kBodySize = 41;
  static constexpr shared::MessageType kMessageType =
      shared::MessageType::Trade;
};

struct Heartbeat {
  std::uint64_t ts_ns;
  static constexpr std::size_t kBodySize = 8;
  static constexpr shared::MessageType kMessageType =
      shared::MessageType::Heartbeat;
};

enum class SessionState : std::uint8_t {
  Open = 0,
  Halt = 1,
  Close = 2,
};

struct SessionControl {
  std::uint64_t ts_ns;
  SessionState state;
  static constexpr std::size_t kBodySize = 9;
  static constexpr shared::MessageType kMessageType =
      shared::MessageType::SessionControl;
};

using MarketDataMessage = std::variant<Quote, Trade, Heartbeat, SessionControl>;

inline std::ostream& operator<<(std::ostream& os, const Quote& quote) {
  os << "symbol=";
  for (const char& c : quote.symbol) {
    if (c == '\0') break;
    os << c;
  }
  os << " | timestamp=" << quote.ts_ns;
  os << " | bid_qty=" << quote.bid_qty;
  os << " | bid_px=" << quote.bid_px;
  os << " | ask_qty=" << quote.ask_qty;
  os << " | ask_px=" << quote.ask_px;
  return os;
}

inline std::ostream& operator<<(std::ostream& os, const Trade& trade) {
  os << "symbol=";
  for (const char& c : trade.symbol) {
    if (c == '\0') break;
    os << c;
  }
  os << " | timestamp=" << trade.ts_ns;
  os << " | qty=" << trade.qty;
  os << " | px=" << trade.px;
  os << " | aggressor=" << trade.aggressor;
  os << " | id=" << trade.id;
  return os;
}

}  // namespace slipstream::market_data

#endif  // SLIPSTREAM_WIRE_MARKET_DATA_H
