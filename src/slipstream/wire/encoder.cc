#include <slipstream/wire/encoder.h>

#include <cstddef>
#include <cstring>
#include <span>

namespace slipstream::encoder {

namespace {
template <typename Integer>
  requires std::is_integral_v<Integer>
void WriteLittleEndian(Integer value, std::span<std::byte> destination,
                       std::size_t offset) {
  using Unsigned = std::make_unsigned_t<Integer>;
  Unsigned bits = static_cast<Unsigned>(value);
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
      shared::kFrameHeaderSize + market_data::Quote::kBodySize;
  if (destination.size() != kEncodedSize) {
    return std::unexpected(EncodeError::InvalidDestinationSize);
  }

  std::size_t offset = 0;

  // handle frame header
  WriteLittleEndian(static_cast<std::uint16_t>(market_data::Quote::kBodySize),
                    destination, offset);
  destination[offset++] = static_cast<std::byte>(
      market_data::Quote::kMessageType);  // quote message type
  destination[offset++] =
      static_cast<std::byte>(shared::kVersion);  // protocol version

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
  return std::unexpected(EncodeError::NotImplemented);
}

std::expected<std::size_t, EncodeError> Encode(
    const market_data::Heartbeat& heartbeat, std::span<std::byte> destination) {
  return std::unexpected(EncodeError::NotImplemented);
}

std::expected<std::size_t, EncodeError> Encode(
    const market_data::SessionControl& session_control,
    std::span<std::byte> destination) {
  return std::unexpected(EncodeError::NotImplemented);
}

std::expected<std::size_t, EncodeError> Encode(
    const market_data::MarketDataMessage& message,
    std::span<std::byte> destination) {
  return std::unexpected(EncodeError::NotImplemented);
}

}  // namespace slipstream::encoder
