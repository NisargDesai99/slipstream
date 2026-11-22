#include <slipstream/codec/encoder.h>
#include <slipstream/frame.h>
#include <slipstream/market_data.h>
#include <slipstream/order_entry.h>

#include <cstddef>
#include <cstring>
#include <expected>
#include <span>

namespace slipstream::encoder {

namespace {

// TODO: see if this class can be used to make the encode functions simpler
class Writer {
 public:
  explicit Writer(std::span<std::byte> destination)
      : destination_{destination} {}

  template <typename Integer>
    requires std::is_integral_v<Integer>
  void WriteLittleEndian(Integer value, std::span<std::byte> destination,
                         std::size_t& offset) {
    using Unsigned = std::make_unsigned_t<Integer>;
    Unsigned bits = static_cast<Unsigned>(value);
    for (std::size_t i{0}; i < sizeof(Integer); ++i) {
      destination[offset++] =
          static_cast<std::byte>(bits & static_cast<Unsigned>(0xff));
      bits >>= 8;
    }
  }

  // TODO: implement
  void WriteBytes(std::span<const std::byte> bytes) {}

  // TODO: implement
  void WriteByte(std::byte byte) {}

  [[nodiscard]] std::size_t size() const { return offset_; }

 private:
  std::span<std::byte> destination_;
  std::size_t offset_{0};
};

template <typename Integer>
  requires std::is_integral_v<Integer>
void WriteLittleEndian(Integer value, const std::span<std::byte> destination,
                       std::size_t& offset) {
  using Unsigned = std::make_unsigned_t<Integer>;
  auto bits = static_cast<Unsigned>(value);
  for (std::size_t i{0}; i < sizeof(Integer); ++i) {
    destination[offset++] =
        static_cast<std::byte>(bits & static_cast<Unsigned>(0xff));
    bits >>= 8;
  }
}

}  // namespace

std::expected<std::size_t, EncodeError> Encode(
    const market_data::Quote& quote, std::span<std::byte> destination) {
  constexpr std::size_t kEncodedSize =
      frame::kFrameHeaderSize + frame::kQuoteBodySize;
  if (destination.size() != kEncodedSize) {
    return std::unexpected(EncodeError::InvalidDestinationSize);
  }

  std::size_t offset = 0;
  // handle frame header
  WriteLittleEndian(static_cast<std::uint16_t>(frame::kQuoteBodySize),
                    destination, offset);
  destination[offset++] = static_cast<std::byte>(
      market_data::Quote::kMessageType);  // quote message type
  destination[offset++] =
      static_cast<std::byte>(frame::kVersion);  // protocol version

  // body
  std::memcpy(destination.data() + offset, quote.symbol.data(),
              quote.symbol.size());
  offset += quote.symbol.size();
  WriteLittleEndian(quote.ts_ns, destination, offset);
  WriteLittleEndian(quote.bid_qty, destination, offset);
  WriteLittleEndian(quote.bid_px, destination, offset);
  WriteLittleEndian(quote.ask_qty, destination, offset);
  WriteLittleEndian(quote.ask_px, destination, offset);

  return offset;
}

std::expected<std::size_t, EncodeError> Encode(
    const market_data::Trade& trade, std::span<std::byte> destination) {
  constexpr std::size_t kEncodedSize =
      frame::kFrameHeaderSize + frame::kTradeBodySize;
  if (destination.size() != kEncodedSize) {
    return std::unexpected(EncodeError::InvalidDestinationSize);
  }

  std::size_t offset = 0;

  // frame header
  WriteLittleEndian(static_cast<std::uint16_t>(frame::kTradeBodySize),
                    destination, offset);
  destination[offset++] =
      static_cast<std::byte>(market_data::Trade::kMessageType);
  destination[offset++] = static_cast<std::byte>(frame::kVersion);

  // body
  std::memcpy(destination.data() + offset, trade.symbol.data(),
              trade.symbol.size());
  offset += trade.symbol.size();
  WriteLittleEndian(trade.ts_ns, destination, offset);
  WriteLittleEndian(trade.qty, destination, offset);
  WriteLittleEndian(trade.px, destination, offset);
  destination[offset++] =
      static_cast<std::byte>(static_cast<unsigned char>(trade.aggressor));
  WriteLittleEndian(trade.id, destination, offset);

  return offset;
}

std::expected<std::size_t, EncodeError> Encode(
    const market_data::Heartbeat& heartbeat, std::span<std::byte> destination) {
  constexpr std::size_t kEncodedSize =
      frame::kFrameHeaderSize + frame::kHeartbeatBodySize;
  if (destination.size() != kEncodedSize) {
    return std::unexpected(EncodeError::InvalidDestinationSize);
  }

  std::size_t offset = 0;

  // frame header
  WriteLittleEndian(frame::kHeartbeatBodySize, destination, offset);
  destination[offset++] =
      static_cast<std::byte>(market_data::Heartbeat::kMessageType);
  destination[offset++] = static_cast<std::byte>(frame::kVersion);

  // body
  WriteLittleEndian(heartbeat.ts_ns, destination, offset);

  return offset;
}

std::expected<std::size_t, EncodeError> Encode(
    const market_data::SessionControl& session_control,
    std::span<std::byte> destination) {
  constexpr std::size_t kEncodedSize =
      frame::kFrameHeaderSize + frame::kSessionControlBodySize;
  if (destination.size() != kEncodedSize) {
    return std::unexpected(EncodeError::InvalidDestinationSize);
  }

  std::size_t offset = 0;

  // handle frame header
  WriteLittleEndian(frame::kSessionControlBodySize, destination, offset);
  destination[offset++] =
      static_cast<std::byte>(market_data::SessionControl::kMessageType);
  destination[offset++] = static_cast<std::byte>(frame::kVersion);

  // body
  WriteLittleEndian(session_control.ts_ns, destination, offset);
  destination[offset++] = static_cast<std::byte>(session_control.state);

  return offset;
}

std::expected<std::size_t, EncodeError> Encode(
    const market_data::MarketDataMessage& message,
    std::span<std::byte> destination) {
  return std::visit(
      [&](const auto& value) { return Encode(value, destination); }, message);
}

std::expected<std::size_t, EncodeError> Encode(
    const order_entry::NewOrder& new_order, std::span<std::byte> destination) {
  constexpr std::size_t kEncodedSize =
      frame::kFrameHeaderSize + frame::kNewOrderBodySize;
  if (destination.size() != kEncodedSize) {
    return std::unexpected(EncodeError::InvalidDestinationSize);
  }

  std::size_t offset = 0;

  // frame header
  WriteLittleEndian(frame::kNewOrderBodySize, destination, offset);
  destination[offset++] =
      static_cast<std::byte>(order_entry::NewOrder::kMessageType);
  destination[offset++] = static_cast<std::byte>(frame::kVersion);

  // body
  WriteLittleEndian(new_order.client_order_id, destination, offset);
  std::memcpy(destination.data() + offset, new_order.symbol.data(),
              new_order.symbol.size());
  offset += new_order.symbol.size();
  destination[offset++] =
      static_cast<std::byte>(static_cast<unsigned char>(new_order.status));
  WriteLittleEndian(new_order.ts_ns, destination, offset);
  WriteLittleEndian(new_order.trade_id, destination, offset);
  destination[offset++] =
      static_cast<std::byte>(static_cast<unsigned char>(new_order.side));
  WriteLittleEndian(new_order.qty, destination, offset);
  WriteLittleEndian(new_order.limit_px, destination, offset);

  return offset;
}

std::expected<std::size_t, EncodeError> Encode(
    const order_entry::OrderEntryMessage& message,
    std::span<std::byte> destination) {
  return std::visit(
      [&](const auto& value) { return Encode(value, destination); }, message);
}

std::expected<std::size_t, EncodeError> Encode(
    const synchronization::Ready& message, std::span<std::byte> destination) {
  constexpr auto body_size = synchronization::Ready::kBodySize;
  if (destination.size() != frame::kFrameHeaderSize + body_size) {
    return std::unexpected(EncodeError::InvalidDestinationSize);
  }
  std::size_t offset = 0;
  WriteLittleEndian(body_size, destination, offset);
  destination[offset++] = static_cast<std::byte>(synchronization::Ready::kMessageType);
  destination[offset++] = static_cast<std::byte>(frame::kVersion);
  WriteLittleEndian(message.first_csv_ts_ns, destination, offset);
  WriteLittleEndian(message.dataset_hash, destination, offset);
  return offset;
}

std::expected<std::size_t, EncodeError> Encode(
    const synchronization::Start& message, std::span<std::byte> destination) {
  constexpr auto body_size = synchronization::Start::kBodySize;
  if (destination.size() != frame::kFrameHeaderSize + body_size) {
    return std::unexpected(EncodeError::InvalidDestinationSize);
  }
  std::size_t offset = 0;
  WriteLittleEndian(body_size, destination, offset);
  destination[offset++] = static_cast<std::byte>(synchronization::Start::kMessageType);
  destination[offset++] = static_cast<std::byte>(frame::kVersion);
  WriteLittleEndian(message.run_id, destination, offset);
  WriteLittleEndian(message.first_csv_ts_ns, destination, offset);
  WriteLittleEndian(message.start_at_unix_ns, destination, offset);
  return offset;
}

std::expected<std::size_t, EncodeError> Encode(
    const synchronization::StartAck& message, std::span<std::byte> destination) {
  constexpr auto body_size = synchronization::StartAck::kBodySize;
  if (destination.size() != frame::kFrameHeaderSize + body_size) {
    return std::unexpected(EncodeError::InvalidDestinationSize);
  }
  std::size_t offset = 0;
  WriteLittleEndian(body_size, destination, offset);
  destination[offset++] = static_cast<std::byte>(synchronization::StartAck::kMessageType);
  destination[offset++] = static_cast<std::byte>(frame::kVersion);
  WriteLittleEndian(message.run_id, destination, offset);
  return offset;
}

std::expected<std::size_t, EncodeError> Encode(
    const order_entry::ExecReport& message, std::span<std::byte> destination) {
  constexpr auto body_size = frame::kExecReportBodySize;
  if (destination.size() != frame::kFrameHeaderSize + body_size) {
    return std::unexpected(EncodeError::InvalidDestinationSize);
  }
  std::size_t offset = 0;
  WriteLittleEndian(body_size, destination, offset);
  destination[offset++] = static_cast<std::byte>(frame::MessageType::ExecReport);
  destination[offset++] = static_cast<std::byte>(frame::kVersion);
  WriteLittleEndian(message.client_order_id, destination, offset);
  WriteLittleEndian(message.ts_ns, destination, offset);
  destination[offset++] = static_cast<std::byte>(message.status);
  WriteLittleEndian(message.filled_qty, destination, offset);
  WriteLittleEndian(message.avg_px, destination, offset);
  destination[offset++] = static_cast<std::byte>(message.reason_code);
  return offset;
}

}  // namespace slipstream::encoder
