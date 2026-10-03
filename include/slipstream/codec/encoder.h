#ifndef SLIPSTREAM_WIRE_ENCODER_H
#define SLIPSTREAM_WIRE_ENCODER_H

#include <slipstream/market_data.h>
#include <slipstream/order_entry.h>

#include <cstddef>
#include <expected>
#include <span>

namespace slipstream::encoder {

enum class EncodeError {
  InvalidDestinationSize,
  NotImplemented,
};

// struct EncodeError {
//   EncodeErrorCode code;
// };

std::expected<std::size_t, EncodeError> Encode(
    const market_data::Quote& quote, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const market_data::Trade& trade, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const market_data::Heartbeat& trade, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const market_data::SessionControl& trade, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> Encode(
    const market_data::MarketDataMessage& message,
    std::span<std::byte> destination);

// TODO: implement this function in cc file
std::expected<std::size_t, EncodeError> Encode(
    const order_entry::OrderEntryMessage& message,
    std::span<std::byte> destination);

}  // namespace slipstream::encoder

#endif  // SLIPSTREAM_WIRE_ENCODER_H
