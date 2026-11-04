#ifndef SLIPSTREAM_TRANSPORT_H
#define SLIPSTREAM_TRANSPORT_H

#include <slipstream/market_data.h>
#include <slipstream/order_entry.h>

#include <functional>
#include <variant>

namespace transport {

using Message = std::variant<slipstream::market_data::MarketDataMessage,
                             slipstream::order_entry::OrderEntryMessage>;

// class IFeedTransport {
//  public:
//   virtual ~IFeedTransport() = default;
//   virtual void start(std::function<void(const MdMessage&)> on_message) = 0;
//   virtual void stop() = 0;
// };

// Alternatively, on a higher level.
class Transport {
 public:
  virtual ~Transport() = default;
  virtual void OnMessage(const Message& msg) = 0;
};
}  // namespace transport

#endif  // SLIPSTREAM_TRANSPORT_H
