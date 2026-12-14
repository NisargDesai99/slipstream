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
  Status status;  // Strategy assessment; R does not prevent simulated fills.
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
  std::uint8_t status;  // 0=ACK, 1=FILL, 2=PARTIAL, 3=invalid-input REJECT.
  Quantity filled_qty;
  Price avg_px;
  // ACK carries the assessment reason; fills use zero. 1=invalid/duplicate,
  // 2=band/liquidity, 3=quantity, 4=participation, 5=missing arrival benchmark.
  std::uint8_t reason_code;
};

using OrderEntryMessage = std::variant<NewOrder, ExecReport>;

}  // namespace slipstream::order_entry

#endif  // SLIPSTREAM_ORDER_ENTRY_H
