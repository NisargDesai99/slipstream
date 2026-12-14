#include <slipstream/codec/decoder.h>
#include <slipstream/frame.h>
#include <slipstream/types.h>

#include <bit>
#include <concepts>
#include <cstddef>
#include <cstring>
#include <expected>
#include <span>
#include <type_traits>
#include <utility>

#include "slipstream/market_data.h"

namespace slipstream::decoder {

namespace {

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

  return std::bit_cast<Integer>(bits);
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
    frame::FrameHeader& out) {
  using MessageType = std::underlying_type<frame::MessageType>;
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
      frame::kFrameHeaderSize + frame::kQuoteBodySize;
  if (bytes.size() != kExpectedQuoteSize) {
    return std::unexpected(DecodeError::UnexpectedMessageSize);
  }

  std::size_t offset = 0;
  // decode frame header
  frame::FrameHeader frame_header{};
  if (auto result = DecodeFrameHeader(bytes, offset, frame_header);
      !result.has_value()) {
    return std::unexpected(result.error());
  }

  if (frame_header.body_len != frame::kQuoteBodySize) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }
  if (frame_header.message_type !=
      static_cast<std::uint8_t>(market_data::Quote::kMessageType)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }
  if (frame_header.version != frame::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }

  // body
  const std::expected<std::span<const std::byte>, DecodeError> symbol =
      ReadRawBytes(bytes, kSymbolSize, offset);
  const std::expected<TimestampNs, DecodeError> ts_ns =
      ReadLittleEndian<TimestampNs>(bytes, offset);
  const std::expected<Quantity, DecodeError> bid_qty =
      ReadLittleEndian<Quantity>(bytes, offset);
  const std::expected<Price, DecodeError> bid_px =
      ReadLittleEndian<Price>(bytes, offset);
  const std::expected<Quantity, DecodeError> ask_qty =
      ReadLittleEndian<Quantity>(bytes, offset);
  const std::expected<Price, DecodeError> ask_px =
      ReadLittleEndian<Price>(bytes, offset);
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
      frame::kFrameHeaderSize + frame::kTradeBodySize;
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
      ReadRawBytes(bytes, kSymbolSize, offset);
  const std::expected<TimestampNs, DecodeError> ts_ns =
      ReadLittleEndian<TimestampNs>(bytes, offset);
  const std::expected<Quantity, DecodeError> qty =
      ReadLittleEndian<Quantity>(bytes, offset);
  const std::expected<Price, DecodeError> px =
      ReadLittleEndian<Price>(bytes, offset);
  const std::expected<std::span<const std::byte>, DecodeError>
      aggressor_expected = ReadRawBytes(bytes, 1, offset);
  const std::expected<std::int64_t, DecodeError> id =
      ReadLittleEndian<std::int64_t>(bytes, offset);
  if (!symbol.has_value() || !ts_ns.has_value() || !qty.has_value() ||
      !px.has_value() || !aggressor_expected.has_value() || !id.has_value()) {
    return std::unexpected(DecodeError::InvalidBody);
  }

  if (*body_len != frame::kTradeBodySize) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }

  if (*message_type !=
      static_cast<std::uint8_t>(market_data::Trade::kMessageType)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }

  if (*version != frame::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }

  const market_data::Aggressor aggressor =
      static_cast<market_data::Aggressor>(aggressor_expected->front());
  if (aggressor != market_data::Aggressor::Buy &&
      aggressor != market_data::Aggressor::Sell &&
      aggressor != market_data::Aggressor::Unknown) {
    return std::unexpected(DecodeError::InvalidBody);
  }

  std::memcpy(trade_out.symbol.data(), symbol->data(), trade_out.symbol.size());
  trade_out.ts_ns = *ts_ns;
  trade_out.qty = *qty;
  trade_out.px = *px;
  std::memcpy(&trade_out.aggressor, &aggressor, 1);
  trade_out.id = *id;
  return true;
}

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        market_data::Heartbeat& heartbeat_out) {
  constexpr std::size_t kExpectedHeartbeatSize =
      frame::kFrameHeaderSize + frame::kHeartbeatBodySize;
  if (bytes.size() != kExpectedHeartbeatSize) {
    return std::unexpected(DecodeError::UnexpectedMessageSize);
  }

  using MessageType = std::underlying_type<frame::MessageType>;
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
  if (*body_len != frame::kHeartbeatBodySize) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }
  if (*message_type !=
      static_cast<uint8_t>(market_data::Heartbeat::kMessageType)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }
  if (*version != frame::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }
  // body
  const std::expected<TimestampNs, DecodeError> ts_ns =
      ReadLittleEndian<TimestampNs>(bytes, offset);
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
      frame::kFrameHeaderSize + frame::kSessionControlBodySize;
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
  if (*body_len != frame::kSessionControlBodySize) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }
  if (*message_type !=
      static_cast<uint8_t>(market_data::SessionControl::kMessageType)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }
  if (*version != frame::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }
  // body
  using State = market_data::SessionState;
  using UnderlyingState = std::underlying_type_t<State>;
  const std::expected<TimestampNs, DecodeError> ts_ns =
      ReadLittleEndian<TimestampNs>(bytes, offset);
  const std::expected<UnderlyingState, DecodeError> raw_state =
      ReadLittleEndian<UnderlyingState>(bytes, offset);
  if (!ts_ns.has_value() || !raw_state.has_value()) {
    return std::unexpected(DecodeError::InvalidBody);
  }

  const State state = static_cast<State>(*raw_state);
  if (state != State::Open && state != State::Halt && state != State::Close) {
    return std::unexpected(DecodeError::InvalidBody);
  }

  session_control_out.ts_ns = *ts_ns;
  session_control_out.state = state;
  return true;
}

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        order_entry::NewOrder& new_order_out) {
  constexpr std::size_t kExpectedNewOrderSize =
      frame::kFrameHeaderSize + frame::kNewOrderBodySize;
  if (bytes.size() != kExpectedNewOrderSize) {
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
  if (*body_len != frame::kNewOrderBodySize) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }
  if (*message_type !=
      static_cast<uint8_t>(order_entry::NewOrder::kMessageType)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }
  if (*version != frame::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }

  // body
  const std::expected<std::uint64_t, DecodeError> client_order_id =
      ReadLittleEndian<std::uint64_t>(bytes, offset);
  const std::expected<std::span<const std::byte>, DecodeError> symbol =
      ReadRawBytes(bytes, kSymbolSize, offset);
  const std::expected<std::span<const std::byte>, DecodeError> status_expected =
      ReadRawBytes(bytes, 1, offset);
  const std::expected<TimestampNs, DecodeError> ts_ns =
      ReadLittleEndian<TimestampNs>(bytes, offset);
  const std::expected<std::int64_t, DecodeError> trade_id =
      ReadLittleEndian<std::int64_t>(bytes, offset);
  const std::expected<std::span<const std::byte>, DecodeError> side_expected =
      ReadRawBytes(bytes, 1, offset);
  const std::expected<Quantity, DecodeError> qty =
      ReadLittleEndian<Quantity>(bytes, offset);
  const std::expected<Price, DecodeError> limit_px =
      ReadLittleEndian<Price>(bytes, offset);

  if (!client_order_id.has_value() || !symbol.has_value() ||
      !status_expected.has_value() || !ts_ns.has_value() ||
      !trade_id.has_value() || !side_expected.has_value() || !qty.has_value() ||
      !limit_px.has_value()) {
    return std::unexpected(DecodeError::InvalidBody);
  }

  const order_entry::Status status =
      static_cast<order_entry::Status>(status_expected->front());
  const order_entry::Side side =
      static_cast<order_entry::Side>(side_expected->front());
  if (status != order_entry::Status::Accepted &&
      status != order_entry::Status::Rejected) {
    return std::unexpected(DecodeError::InvalidBody);
  }
  if (side != order_entry::Side::Buy && side != order_entry::Side::Sell) {
    return std::unexpected(DecodeError::InvalidBody);
  }

  new_order_out.client_order_id = *client_order_id;
  std::memcpy(new_order_out.symbol.data(), symbol->data(),
              new_order_out.symbol.size());
  new_order_out.status = status;
  new_order_out.ts_ns = *ts_ns;
  new_order_out.trade_id = *trade_id;
  new_order_out.side = side;
  new_order_out.qty = *qty;
  new_order_out.limit_px = *limit_px;

  return true;
}

namespace {
template <typename Message, typename Variant>
std::expected<bool, DecodeError> DecodeAs(
    const std::span<const std::byte>& bytes, Variant& message_out) {
  Message decoded_message{};
  auto result = Decode(bytes, decoded_message);
  if (!result) {
    return std::unexpected(result.error());
  }
  message_out = std::move(decoded_message);
  return result;
}

}  // namespace

std::expected<bool, DecodeError> Decode(
    const std::span<const std::byte>& bytes,
    market_data::MarketDataMessage& message_out) {
  std::size_t offset = 0;
  frame::FrameHeader frame_header{};
  if (!DecodeFrameHeader(bytes, offset, frame_header)) {
    return std::unexpected(DecodeError::InvalidFrameHeader);
  }

  switch (static_cast<frame::MessageType>(frame_header.message_type)) {
    case frame::MessageType::Quote:
      return DecodeAs<market_data::Quote>(bytes, message_out);
    case frame::MessageType::Trade:
      return DecodeAs<market_data::Trade>(bytes, message_out);
    case frame::MessageType::Heartbeat:
      return DecodeAs<market_data::Heartbeat>(bytes, message_out);
    case frame::MessageType::SessionControl:
      return DecodeAs<market_data::SessionControl>(bytes, message_out);
    default:
      return std::unexpected(DecodeError::InvalidMessageType);
  }
}

std::expected<bool, DecodeError> Decode(
    const std::span<const std::byte>& bytes,
    order_entry::OrderEntryMessage& message_out) {
  std::size_t offset = 0;
  frame::FrameHeader frame_header{};
  if (!DecodeFrameHeader(bytes, offset, frame_header)) {
    return std::unexpected(DecodeError::InvalidFrameHeader);
  }
  switch (static_cast<frame::MessageType>(frame_header.message_type)) {
    case frame::MessageType::NewOrder:
      return DecodeAs<order_entry::NewOrder>(bytes, message_out);
    case frame::MessageType::ExecReport:
      return DecodeAs<order_entry::ExecReport>(bytes, message_out);
    default:
      return std::unexpected(DecodeError::InvalidMessageType);
  }
}

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        synchronization::Ready& message) {
  constexpr auto body_size = synchronization::Ready::kBodySize;
  if (bytes.size() != frame::kFrameHeaderSize + body_size) {
    return std::unexpected(DecodeError::UnexpectedMessageSize);
  }
  std::size_t offset = 0;
  frame::FrameHeader header{};
  if (auto result = DecodeFrameHeader(bytes, offset, header); !result) {
    return std::unexpected(result.error());
  }
  if (header.version != frame::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }
  if (header.body_len != body_size) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }
  if (header.message_type !=
      static_cast<std::uint8_t>(synchronization::Ready::kMessageType)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }
  const auto first_csv_ts_ns = ReadLittleEndian<std::uint64_t>(bytes, offset);
  const auto dataset_hash = ReadLittleEndian<std::uint64_t>(bytes, offset);
  if (!first_csv_ts_ns || !dataset_hash) {
    return std::unexpected(DecodeError::InvalidBody);
  }
  message = {*first_csv_ts_ns, *dataset_hash};
  return true;
}

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        synchronization::Start& message) {
  constexpr auto body_size = synchronization::Start::kBodySize;
  if (bytes.size() != frame::kFrameHeaderSize + body_size) {
    return std::unexpected(DecodeError::UnexpectedMessageSize);
  }
  std::size_t offset = 0;
  frame::FrameHeader header{};
  if (auto result = DecodeFrameHeader(bytes, offset, header); !result) {
    return std::unexpected(result.error());
  }
  if (header.version != frame::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }
  if (header.body_len != body_size) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }
  if (header.message_type !=
      static_cast<std::uint8_t>(synchronization::Start::kMessageType)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }
  const auto run_id = ReadLittleEndian<std::uint64_t>(bytes, offset);
  const auto first_csv_ts_ns = ReadLittleEndian<std::uint64_t>(bytes, offset);
  const auto start_at_unix_ns = ReadLittleEndian<std::uint64_t>(bytes, offset);
  if (!run_id || !first_csv_ts_ns || !start_at_unix_ns) {
    return std::unexpected(DecodeError::InvalidBody);
  }
  message = {*run_id, *first_csv_ts_ns, *start_at_unix_ns};
  return true;
}

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        synchronization::StartAck& message) {
  constexpr auto body_size = synchronization::StartAck::kBodySize;
  if (bytes.size() != frame::kFrameHeaderSize + body_size) {
    return std::unexpected(DecodeError::UnexpectedMessageSize);
  }
  std::size_t offset = 0;
  frame::FrameHeader header{};
  if (auto result = DecodeFrameHeader(bytes, offset, header); !result) {
    return std::unexpected(result.error());
  }
  if (header.version != frame::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }
  if (header.body_len != body_size) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }
  if (header.message_type !=
      static_cast<std::uint8_t>(synchronization::StartAck::kMessageType)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }
  const auto run_id = ReadLittleEndian<std::uint64_t>(bytes, offset);
  if (!run_id) {
    return std::unexpected(DecodeError::InvalidBody);
  }
  message = {*run_id};
  return true;
}

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        order_entry::ExecReport& message) {
  constexpr auto body_size = frame::kExecReportBodySize;
  if (bytes.size() != frame::kFrameHeaderSize + body_size) {
    return std::unexpected(DecodeError::UnexpectedMessageSize);
  }
  std::size_t offset = 0;
  frame::FrameHeader header{};
  if (auto result = DecodeFrameHeader(bytes, offset, header); !result) {
    return std::unexpected(result.error());
  }
  if (header.version != frame::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }
  if (header.body_len != body_size) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }
  if (header.message_type !=
      static_cast<std::uint8_t>(frame::MessageType::ExecReport)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }
  const auto client_order_id = ReadLittleEndian<std::uint64_t>(bytes, offset);
  const auto ts_ns = ReadLittleEndian<std::uint64_t>(bytes, offset);
  const auto status = ReadLittleEndian<std::uint8_t>(bytes, offset);
  const auto filled_qty = ReadLittleEndian<std::uint32_t>(bytes, offset);
  const auto avg_px = ReadLittleEndian<std::int64_t>(bytes, offset);
  const auto reason_code = ReadLittleEndian<std::uint8_t>(bytes, offset);
  if (!client_order_id || !ts_ns || !status || !filled_qty || !avg_px ||
      !reason_code) {
    return std::unexpected(DecodeError::InvalidBody);
  }
  message = {*client_order_id, *ts_ns,  *status,
             *filled_qty,      *avg_px, *reason_code};
  return true;
}

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        synchronization::Progress& message) {
  if (bytes.size() !=
      frame::kFrameHeaderSize + synchronization::Progress::kBodySize) {
    return std::unexpected(DecodeError::UnexpectedMessageSize);
  }
  std::size_t offset = 0;
  frame::FrameHeader header{};
  if (!DecodeFrameHeader(bytes, offset, header)) {
    return std::unexpected(DecodeError::InvalidFrameHeader);
  }
  if (header.version != frame::kVersion) {
    return std::unexpected(DecodeError::UnsupportedVersion);
  }
  if (header.body_len != synchronization::Progress::kBodySize) {
    return std::unexpected(DecodeError::InvalidBodySize);
  }
  if (header.message_type !=
      static_cast<std::uint8_t>(synchronization::Progress::kMessageType)) {
    return std::unexpected(DecodeError::InvalidMessageType);
  }
  const auto next = ReadLittleEndian<std::uint64_t>(bytes, offset);
  if (!next) {
    return std::unexpected(DecodeError::InvalidBody);
  }
  message = {*next};
  return true;
}
}  // namespace slipstream::decoder
