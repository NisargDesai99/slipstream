#include <slipstream/wire/decoder.h>

#include <cstring>

namespace slipstream::decoder {

namespace {

// TODO: see if this will be useful later
class ByteReader {
 public:
 private:
  std::span<const std::byte> bytes_;
  std::size_t offset_{0};
};

template <std::integral Integer>
  requires(!std::same_as<std::remove_cv_t<Integer>, bool>)
std::expected<Integer, DecodeError> ReadLittleEndian(
    const std::span<const std::byte> bytes, std::size_t& offset) {
  if (bytes.size() - offset < sizeof(Integer)) {
    return std::unexpected(DecodeError::UnexpectedEnd);
  }

  using Unsigned = std::make_unsigned_t<Integer>;
  Unsigned bits{0};
  for (std::size_t i{0}; i < sizeof(Integer); ++i) {
    const auto byte = std::to_integer<Unsigned>(bytes[offset++]);
    bits |= byte << (i * 8);
  }

  if constexpr (std::is_integral_v<Integer>) {
    return std::bit_cast<Integer>(bits);
  } else {
    return bits;
  }
}

// To be used for chars
std::expected<std::span<const std::byte>, DecodeError> ReadRawBytes(
    const std::span<const std::byte> bytes, const std::size_t count,
    std::size_t& offset) {
  if (bytes.size() - offset < count) {
    return std::unexpected(DecodeError::UnexpectedEnd);
  }

  const auto raw_bytes = bytes.subspan(offset, count);
  offset += count;
  return raw_bytes;
}

std::expected<bool, DecodeError> DecodeFrameHeader(
    const std::span<const std::byte> bytes, std::size_t& offset,
    shared::FrameHeader& out) {
  using MessageType = std::underlying_type<shared::MessageType>;
  const std::expected<uint16_t, DecodeError> body_len =
      ReadLittleEndian<uint16_t>(bytes, offset);
  const std::expected<MessageType::type, DecodeError> message_type =
      ReadLittleEndian<MessageType::type>(bytes, offset);
  const std::expected<uint8_t, DecodeError> version =
      ReadLittleEndian<uint8_t>(bytes, offset);
  if (!body_len || !message_type || !version) {
    return std::unexpected(DecodeError::UnexpectedEnd);
  }
  out.body_len = *body_len;
  out.message_type = *message_type;
  out.version = *version;
  return true;
}
}  // namespace

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        market_data::Quote& quote_out) {
  constexpr std::size_t kExpectedQuoteSize =
      shared::kFrameHeaderSize + market_data::Quote::kBodySize;
  if (bytes.size() != kExpectedQuoteSize) {
    return std::unexpected(DecodeError::UnexpectedMessageSize);
  }

  std::size_t offset = 0;
  // decode frame header
  shared::FrameHeader frame_header{};
  if (auto result = DecodeFrameHeader(bytes, offset, frame_header);
      !result.has_value()) {
    return std::unexpected(result.error());
  }

  if (frame_header.body_len != market_data::Quote::kBodySize) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }
  if (frame_header.message_type !=
      static_cast<std::uint8_t>(market_data::Quote::kMessageType)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }
  if (frame_header.version != shared::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }

  // body
  const std::expected<std::span<const std::byte>, DecodeError> symbol =
      ReadRawBytes(bytes, market_data::kSymbolSize, offset);
  const std::expected<std::uint64_t, DecodeError> ts_ns =
      ReadLittleEndian<std::uint64_t>(bytes, offset);
  const std::expected<std::uint32_t, DecodeError> bid_qty =
      ReadLittleEndian<std::uint32_t>(bytes, offset);
  const std::expected<std::int64_t, DecodeError> bid_px =
      ReadLittleEndian<std::int64_t>(bytes, offset);
  const std::expected<std::uint32_t, DecodeError> ask_qty =
      ReadLittleEndian<std::uint32_t>(bytes, offset);
  const std::expected<std::int64_t, DecodeError> ask_px =
      ReadLittleEndian<std::int64_t>(bytes, offset);
  if (!symbol.has_value() || !ts_ns.has_value() || !bid_qty.has_value() ||
      !bid_px.has_value() || !ask_qty.has_value() || !ask_px.has_value()) {
    return std::unexpected(DecodeError::InvalidBody);
  }

  std::memcpy(quote_out.symbol.data(), symbol->data(), quote_out.symbol.size());
  quote_out.ts_ns = *ts_ns;
  quote_out.bid_qty = *bid_qty;
  quote_out.bid_px = *bid_px;
  quote_out.ask_qty = *ask_qty;
  quote_out.ask_px = *ask_px;
  return true;
}

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        market_data::Trade& trade_out) {
  constexpr std::size_t kExpectedTradeSize =
      shared::kFrameHeaderSize + market_data::Trade::kBodySize;
  if (bytes.size() != kExpectedTradeSize) {
    return std::unexpected(DecodeError::UnexpectedMessageSize);
  }

  std::size_t offset = 0;
  // decode frame header
  const std::expected<uint16_t, DecodeError> body_len =
      ReadLittleEndian<uint16_t>(bytes, offset);
  const std::expected<uint8_t, DecodeError> message_type =
      ReadLittleEndian<uint8_t>(bytes, offset);
  const std::expected<uint8_t, DecodeError> version =
      ReadLittleEndian<uint8_t>(bytes, offset);
  if (!body_len.has_value() || !message_type.has_value() ||
      !version.has_value()) {
    return std::unexpected(DecodeError::InvalidFrameHeader);
  }
  // body
  const std::expected<std::span<const std::byte>, DecodeError> symbol =
      ReadRawBytes(bytes, market_data::kSymbolSize, offset);
  const std::expected<std::uint64_t, DecodeError> ts_ns =
      ReadLittleEndian<std::uint64_t>(bytes, offset);
  const std::expected<std::uint32_t, DecodeError> qty =
      ReadLittleEndian<std::uint32_t>(bytes, offset);
  const std::expected<std::int64_t, DecodeError> px =
      ReadLittleEndian<std::int64_t>(bytes, offset);
  const std::expected<std::span<const std::byte>, DecodeError> aggressor =
      ReadRawBytes(bytes, 1, offset);
  const std::expected<std::int64_t, DecodeError> id =
      ReadLittleEndian<std::int64_t>(bytes, offset);
  if (!symbol.has_value() || !ts_ns.has_value() || !qty.has_value() ||
      !px.has_value() || !aggressor.has_value() || !id.has_value()) {
    return std::unexpected(DecodeError::InvalidBody);
  }

  if (*body_len != market_data::Trade::kBodySize) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }

  if (*message_type !=
      static_cast<std::uint8_t>(market_data::Trade::kMessageType)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }

  if (*version != shared::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }

  std::memcpy(trade_out.symbol.data(), symbol->data(), trade_out.symbol.size());
  trade_out.ts_ns = *ts_ns;
  trade_out.qty = *qty;
  trade_out.px = *px;
  std::memcpy(&trade_out.aggressor, aggressor->data(), 1);
  trade_out.id = *id;
  return true;
}

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        market_data::Heartbeat& heartbeat_out) {
  constexpr std::size_t kExpectedHeartbeatSize =
      shared::kFrameHeaderSize + market_data::Heartbeat::kBodySize;
  if (bytes.size() != kExpectedHeartbeatSize) {
    return std::unexpected(DecodeError::UnexpectedMessageSize);
  }

  using MessageType = std::underlying_type<shared::MessageType>;
  std::size_t offset = 0;
  // decode frame header
  const std::expected<uint16_t, DecodeError> body_len =
      ReadLittleEndian<uint16_t>(bytes, offset);
  const std::expected<MessageType::type, DecodeError> message_type =
      ReadLittleEndian<MessageType::type>(bytes, offset);
  const std::expected<uint8_t, DecodeError> version =
      ReadLittleEndian<uint8_t>(bytes, offset);
  if (!body_len.has_value() || !message_type.has_value() ||
      !version.has_value()) {
    return std::unexpected(DecodeError::InvalidFrameHeader);
  }
  if (*body_len != market_data::Heartbeat::kBodySize) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }
  if (*message_type !=
      static_cast<uint8_t>(market_data::Heartbeat::kMessageType)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }
  if (*version != shared::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }
  // body
  const std::expected<std::uint64_t, DecodeError> ts_ns =
      ReadLittleEndian<std::uint64_t>(bytes, offset);
  if (!ts_ns.has_value()) {
    return std::unexpected(DecodeError::InvalidBody);
  }
  heartbeat_out.ts_ns = *ts_ns;
  return true;
}

std::expected<bool, DecodeError> Decode(
    const std::span<const std::byte>& bytes,
    market_data::SessionControl& session_control_out) {
  constexpr std::size_t kExpectedSessionControlSize =
      shared::kFrameHeaderSize + market_data::SessionControl::kBodySize;
  if (bytes.size() != kExpectedSessionControlSize) {
    return std::unexpected(DecodeError::UnexpectedMessageSize);
  }

  std::size_t offset = 0;
  // decode frame header
  const std::expected<uint16_t, DecodeError> body_len =
      ReadLittleEndian<uint16_t>(bytes, offset);
  const std::expected<uint8_t, DecodeError> message_type =
      ReadLittleEndian<uint8_t>(bytes, offset);
  const std::expected<uint8_t, DecodeError> version =
      ReadLittleEndian<uint8_t>(bytes, offset);
  if (!body_len.has_value() || !message_type.has_value() ||
      !version.has_value()) {
    return std::unexpected(DecodeError::InvalidFrameHeader);
  }
  if (*body_len != market_data::SessionControl::kBodySize) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }
  if (*message_type !=
      static_cast<uint8_t>(market_data::SessionControl::kMessageType)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }
  if (*version != shared::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }
  // body
  using SessionState = std::underlying_type<market_data::SessionState>;
  const std::expected<std::uint64_t, DecodeError> ts_ns =
      ReadLittleEndian<std::uint64_t>(bytes, offset);
  const std::expected<SessionState::type, DecodeError> state =
      ReadLittleEndian<SessionState::type>(bytes, offset);
  if (!ts_ns.has_value() || !state.has_value()) {
    return std::unexpected(DecodeError::InvalidBody);
  }
  session_control_out.ts_ns = *ts_ns;
  session_control_out.state = static_cast<market_data::SessionState>(*state);
  return true;
}

template <typename Message>
std::expected<bool, DecodeError> DecodeAs(
    const std::span<const std::byte>& bytes,
    market_data::MarketDataMessage& message_out) {
  Message decoded_message{};
  auto result = Decode(bytes, decoded_message);
  if (!result) {
    std::unexpected(result.error());
  }
  message_out = std::move(decoded_message);
  return result;
}

std::expected<bool, DecodeError> Decode(
    const std::span<const std::byte>& bytes,
    market_data::MarketDataMessage& message_out) {
  std::size_t offset = 0;
  shared::FrameHeader frame_header{};
  if (!DecodeFrameHeader(bytes, offset, frame_header)) {
    return std::unexpected(DecodeError::InvalidFrameHeader);
  }

  switch (static_cast<shared::MessageType>(frame_header.message_type)) {
    case shared::MessageType::Quote:
      return DecodeAs<market_data::Quote>(bytes, message_out);
    case shared::MessageType::Trade:
      return DecodeAs<market_data::Trade>(bytes, message_out);
    case shared::MessageType::Heartbeat:
      return DecodeAs<market_data::Heartbeat>(bytes, message_out);
    case shared::MessageType::SessionControl:
      return DecodeAs<market_data::SessionControl>(bytes, message_out);
  }
  return std::unexpected(DecodeError::InvalidMessageType);
}

}  // namespace slipstream::decoder
