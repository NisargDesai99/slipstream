#ifndef SLIPSTREAM_ORDER_ENTRY_H
#define SLIPSTREAM_ORDER_ENTRY_H

#include <slipstream/types.h>

#include <cstdint>
#include <variant>

#include "slipstream/frame.h"

namespace slipstream::order_entry {

enum class Status : char {
  Accepted = 'A',
  Rejected = 'R',
};

enum class Side : char {
  Buy = 'B',
  Sell = 'S',
};

struct NewOrder {
  std::uint64_t client_order_id;
  Symbol symbol;
  Status status;
  TimestampNs ts_ns;
  std::int64_t trade_id;
  Side side;
  Quantity qty;
  Price limit_px;
  static constexpr frame::MessageType kMessageType =
      frame::MessageType::NewOrder;
};

struct ExecReport {
  std::uint64_t client_order_id;
  TimestampNs ts_ns;
  std::uint8_t status;
  Quantity filled_qty;
  Price avg_px;
  std::uint8_t reason_code;
};

using OrderEntryMessage = std::variant<NewOrder, ExecReport>;

}  // namespace slipstream::order_entry

#endif  // SLIPSTREAM_ORDER_ENTRY_H
