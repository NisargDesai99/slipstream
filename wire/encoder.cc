#include "encoder.h"

namespace slipstream::encoder {

std::expected<std::size_t, EncodeError> EncodeQuote(
    const market_data::Quote& quote, std::span<std::byte> destination) {}

std::expected<std::size_t, EncodeError> EncodeTrade(
    const market_data::Trade& trade, std::span<std::byte> destination) {}

std::expected<std::size_t, EncodeError> EncodeHeartbeat(
    const market_data::Heartbeat& heartbeat, std::span<std::byte> destination) {
}

std::expected<std::size_t, EncodeError> EncodeSessionControl(
    const market_data::SessionControl& session_control,
    std::span<std::byte> destination) {}

}  // namespace slipstream::encoder
