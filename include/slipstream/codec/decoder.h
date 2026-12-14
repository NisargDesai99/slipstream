#ifndef SLIPSTREAM_WIRE_DECODER_H
#define SLIPSTREAM_WIRE_DECODER_H

#include <session/sync_control.h>
#include <slipstream/market_data.h>
#include <slipstream/order_entry.h>

#include <cstddef>
#include <expected>
#include <span>
#include <string_view>

namespace slipstream::decoder {

enum class DecodeError {
  InvalidMessageType,
  UnexpectedEnd,
  UnexpectedMessageSize,
  InvalidFrameHeader,
  InvalidBody,
  InvalidBodySize,
  UnsupportedVersion,
};

constexpr std::string_view to_string(DecodeError error) noexcept {
  switch (error) {
    case DecodeError::InvalidMessageType:
      return "InvalidMessageType";
    case DecodeError::UnexpectedEnd:
      return "UnexpectedEnd";
    case DecodeError::UnexpectedMessageSize:
      return "UnexpectedMessageSize";
    case DecodeError::InvalidFrameHeader:
      return "InvalidFrameHeader";
    case DecodeError::InvalidBody:
      return "InvalidBody";
    case DecodeError::InvalidBodySize:
      return "InvalidBodySize";
    case DecodeError::UnsupportedVersion:
      return "UnsupportedVersion";
    default:
      return "Unknown DecodeError";
  }
}

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        market_data::Quote& quote_out);

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        market_data::Trade& trade_out);

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        market_data::Heartbeat& heartbeat_out);

std::expected<bool, DecodeError> Decode(
    const std::span<const std::byte>& bytes,
    market_data::SessionControl& session_control_out);

std::expected<bool, DecodeError> Decode(
    const std::span<const std::byte>& bytes,
    market_data::MarketDataMessage& message_out);

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        order_entry::NewOrder& new_order_out);

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        order_entry::ExecReport& exec_report);

std::expected<bool, DecodeError> Decode(
    const std::span<const std::byte>& bytes,
    order_entry::OrderEntryMessage& order_entry_message);

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        synchronization::Ready& message);

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        synchronization::Start& message);

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        synchronization::StartAck& message);

std::expected<bool, DecodeError> Decode(const std::span<const std::byte>& bytes,
                                        synchronization::Progress& message);
}  // namespace slipstream::decoder

#endif  // SLIPSTREAM_WIRE_DECODER_H
