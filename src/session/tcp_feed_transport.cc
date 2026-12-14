#include <session/framed_connection.h>
#include <session/tcp_feed_transport.h>
#include <slipstream/codec/decoder.h>
#include <slipstream/frame.h>

#include <stdexcept>
#include <string>
#include <utility>

namespace slipstream::session {

TcpFeedTransport::TcpFeedTransport(transport::TcpConnection& connection,
                                   FeedRole role)
    : connection_(connection), role_(role) {
  if (role != FeedRole::MarketData && role != FeedRole::OrderEntry) {
    throw std::invalid_argument("Invalid feed role");
  }
}

TcpFeedTransport::~TcpFeedTransport() {
  Stop();
  Join();
}

void TcpFeedTransport::Start(OnMessage on_message, OnFinished on_finished) {
  if (started_) {
    throw std::logic_error("Feed transport already started");
  }
  if (!on_message || !on_finished) {
    throw std::invalid_argument("Feed transport requires both callbacks");
  }

  reader_ = std::thread([this, on_message = std::move(on_message),
                         on_finished = std::move(on_finished)] {
    Completion completion;
    try {
      ReadLoop(on_message, completion.message_count);
    } catch (...) {
      if (!stop_requested_.load(std::memory_order_acquire)) {
        completion.error = std::current_exception();
      }
    }

    on_finished(std::move(completion));
  });
  started_ = true;
}

void TcpFeedTransport::Stop() noexcept {
  stop_requested_.store(true, std::memory_order_release);
  connection_.ShutdownRead();
}

void TcpFeedTransport::Join() {
  if (reader_.joinable()) {
    reader_.join();
  }
}

void TcpFeedTransport::ReadLoop(const OnMessage& on_message,
                                std::size_t& message_count) {
  FramedConnection frames{connection_};
  const auto allowed = role_ == FeedRole::MarketData
                           ? frame::MessageType::Quote
                           : frame::MessageType::Trade;

  while (!stop_requested_.load(std::memory_order_acquire)) {
    auto bytes = frames.Read();
    if (!bytes || stop_requested_.load(std::memory_order_acquire)) {
      return;
    }

    const auto type = static_cast<frame::MessageType>((*bytes)[2]);
    if (type == frame::MessageType::ReplayProgress) {
      synchronization::Progress progress;
      if (!decoder::Decode(*bytes, progress)) {
        throw std::runtime_error("Invalid replay progress");
      }
      if (!on_message(ReplayInput{progress})) {
        return;
      }
      continue;
    }

    if (type != allowed && type != frame::MessageType::Heartbeat &&
        type != frame::MessageType::SessionControl) {
      throw std::runtime_error("Unexpected message on replay connection");
    }

    market_data::MarketDataMessage decoded;
    if (auto result = decoder::Decode(*bytes, decoded); !result) {
      throw std::runtime_error(std::string{decoder::to_string(result.error())});
    }
    if (type == allowed) {
      ++message_count;
    }

    // CLOSE ends the stream. The session drains previously published messages
    // and handles peer shutdown through the completion callback.
    if (const auto* control =
            std::get_if<market_data::SessionControl>(&decoded);
        control && control->state == market_data::SessionState::Close) {
      return;
    }

    // Include every symbol so the merger can preserve source progress.
    if (!on_message(ReplayInput{std::move(decoded)})) {
      return;
    }
  }
}

}  // namespace slipstream::session
