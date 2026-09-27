#ifndef SLIPSTREAM_WIRE_ENCODER_H
#define SLIPSTREAM_WIRE_ENCODER_H

#include <slipstream/wire/market_data.h>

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

std::expected<std::size_t, EncodeError> EncodeQuote(
    const market_data::Quote& quote, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> EncodeTrade(
    const market_data::Trade& trade, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> EncodeHeartbeat(
    const market_data::Heartbeat& trade, std::span<std::byte> destination);

std::expected<std::size_t, EncodeError> EncodeSessionControl(
    const market_data::SessionControl& trade, std::span<std::byte> destination);

}  // namespace slipstream::encoder

#endif  // SLIPSTREAM_WIRE_ENCODER_H
