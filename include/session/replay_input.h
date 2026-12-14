#ifndef SLIPSTREAM_REPLAY_INPUT_H
#define SLIPSTREAM_REPLAY_INPUT_H

#include <session/sync_control.h>
#include <slipstream/market_data.h>

#include <variant>

namespace slipstream::session {

// Shared by feed readers and the input merger; contains no queue policy.
using ReplayInput =
    std::variant<market_data::MarketDataMessage, synchronization::Progress>;

}  // namespace slipstream::session

#endif  // SLIPSTREAM_REPLAY_INPUT_H
