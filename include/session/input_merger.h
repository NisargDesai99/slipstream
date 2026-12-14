#ifndef SLIPSTREAM_INPUT_MERGER_H
#define SLIPSTREAM_INPUT_MERGER_H
#include <session/replay_input.h>

#include <array>
#include <limits>
#include <optional>
#include <stdexcept>

namespace slipstream::session {
// Processing-thread-only merge. At equal timestamps all MD events precede OE.
class InputMerger {
 public:
  bool HasHead(std::size_t stream) const {
    return streams_.at(stream).head.has_value();
  }

  void Push(std::size_t stream, ReplayInput input) {
    auto& state = streams_.at(stream);
    if (state.finished || state.head) {
      throw std::logic_error("Merge stream cannot accept input");
    }
    if (const auto* progress = std::get_if<synchronization::Progress>(&input)) {
      if (progress->next_ts_ns < state.bound ||
          progress->next_ts_ns < state.last) {
        throw std::invalid_argument("Replay progress decreases");
      }
      state.bound = progress->next_ts_ns;
    } else {
      auto message = std::get<market_data::MarketDataMessage>(std::move(input));
      const auto ts = Time(message);
      if (ts < state.bound || ts < state.last ||
          ts == std::numeric_limits<TimestampNs>::max()) {
        throw std::invalid_argument(
            "Quote timestamps decrease or violate replay progress");
      }
      state.last = ts;
      state.head = std::move(message);
    }
  }

  void Finish(std::size_t stream) { streams_.at(stream).finished = true; }

  bool Done() const {
    return streams_[0].finished && streams_[1].finished && !streams_[0].head &&
           !streams_[1].head;
  }

  std::optional<market_data::MarketDataMessage> Next() {
    auto& md = streams_[0];
    auto& oe = streams_[1];
    if (md.head && oe.head) {
      return Take(Time(*md.head) <= Time(*oe.head) ? md : oe);
    }
    if (md.head && (oe.finished || oe.bound >= Time(*md.head))) {
      return Take(md);
    }
    // Strict > is necessary: more MD quotes at exactly this time may arrive.
    if (oe.head && (md.finished || md.bound > Time(*oe.head))) {
      return Take(oe);
    }
    return std::nullopt;
  }

 private:
  struct Stream {
    std::optional<market_data::MarketDataMessage> head;
    TimestampNs bound = 0;
    TimestampNs last = 0;
    bool finished = false;
  };

  std::array<Stream, 2> streams_;

  static TimestampNs Time(const market_data::MarketDataMessage& msg) {
    return std::visit([](const auto& value) { return value.ts_ns; }, msg);
  }

  static std::optional<market_data::MarketDataMessage> Take(Stream& stream) {
    auto result = std::move(stream.head);
    stream.head.reset();
    return result;
  }
};
}  // namespace slipstream::session
#endif
