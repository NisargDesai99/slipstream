#ifndef SLIPSTREAM_MARKET_DATA_H
#define SLIPSTREAM_MARKET_DATA_H

#include <slipstream/frame.h>
#include <slipstream/types.h>

#include <cstddef>
#include <ostream>
#include <string>
#include <variant>

namespace slipstream::market_data {

enum class Aggressor : char { Buy = 'B', Sell = 'S', Unknown = '?' };

struct Quote {
  Symbol symbol;
  TimestampNs ts_ns;
  Quantity bid_qty;
  Price bid_px;
  Quantity ask_qty;
  Price ask_px;
  static constexpr frame::MessageType kMessageType = frame::MessageType::Quote;
};

struct Trade {
  Symbol symbol;
  TimestampNs ts_ns;
  Quantity qty;
  Price px;
  Aggressor aggressor;
  std::int64_t id;
  static constexpr frame::MessageType kMessageType = frame::MessageType::Trade;
};

struct Heartbeat {
  TimestampNs ts_ns;
  static constexpr frame::MessageType kMessageType =
      frame::MessageType::Heartbeat;
};

enum class SessionState : std::uint8_t {
  Open = 0,
  Halt = 1,
  Close = 2,
};

struct SessionControl {
  TimestampNs ts_ns;
  SessionState state;
  static constexpr frame::MessageType kMessageType =
      frame::MessageType::SessionControl;
};

using MarketDataMessage = std::variant<Quote, Trade, Heartbeat, SessionControl>;

inline std::ostream& operator<<(std::ostream& os, const Quote& quote) {
  os << "QUOTE::symbol=";
  for (const char& c : quote.symbol) {
    if (c == '\0') {
      break;
    }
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
  os << "TRADE::symbol=";
  for (const char& c : trade.symbol) {
    if (c == '\0') {
      break;
    }
    os << c;
  }
  os << " | timestamp=" << trade.ts_ns;
  os << " | qty=" << trade.qty;
  os << " | px=" << trade.px;
  os << " | aggressor=" << static_cast<char>(trade.aggressor);
  os << " | id=" << trade.id;
  return os;
}

inline std::ostream& operator<<(std::ostream& os, const Heartbeat& heartbeat) {
  os << "HEARTBEAT::timestamp=" << heartbeat.ts_ns;
  return os;
}

inline std::ostream& operator<<(std::ostream& os,
                                const SessionControl& session_control) {
  std::string session_state;
  if (session_control.state == SessionState::Open) {
    session_state = "Open";
  } else if (session_control.state == SessionState::Halt) {
    session_state = "Halt";
  } else if (session_control.state == SessionState::Close) {
    session_state = "Close";
  }
  os << "SESSION_CONTROL::timestamp=" << session_control.ts_ns
     << " | state=" << session_state;
  return os;
}

}  // namespace slipstream::market_data

#endif  // SLIPSTREAM_MARKET_DATA_H
