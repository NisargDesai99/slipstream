#ifndef SLIPSTREAM_WIRE_ENCODER_H
#define SLIPSTREAM_WIRE_ENCODER_H

#include <session/sync_control.h>
#include <slipstream/market_data.h>
#include <slipstream/order_entry.h>

#include <cstddef>
#include <expected>
#include <span>

namespace slipstream::encoder {

enum class EncodeError {
  InvalidDestinationSize,
};

std::expected<std::size_t, EncodeError> Encode(
    const synchronization::Progress& message, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const market_data::Quote& quote, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const market_data::Trade& trade, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const market_data::Heartbeat& heartbeat, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const market_data::SessionControl& control,
    std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const market_data::MarketDataMessage& message,
    std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const order_entry::OrderEntryMessage& message,
    std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const synchronization::Ready& message, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const synchronization::Start& message, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const synchronization::StartAck& message, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const order_entry::ExecReport& message, std::span<std::byte> destination);

}  // namespace slipstream::encoder

#endif  // SLIPSTREAM_WIRE_ENCODER_H
