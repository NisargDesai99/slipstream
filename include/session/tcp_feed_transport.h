#ifndef SLIPSTREAM_TCP_FEED_TRANSPORT_H
#define SLIPSTREAM_TCP_FEED_TRANSPORT_H

#include <session/replay_input.h>
#include <transport/tcp.h>

#include <atomic>
#include <cstddef>
#include <exception>
#include <functional>
#include <thread>

namespace slipstream::session {

enum class FeedRole { MarketData, OrderEntry };

// One blocking reader for an already-connected, synchronized replay stream.
// The connection and callback state must outlive this object and its worker.
class TcpFeedTransport {
 public:
  struct Completion {
    std::size_t message_count = 0;  // Quotes on MD, intents on OE.
    std::exception_ptr error;
  };

  // Called serially on the reader thread. Input references are valid only for
  // the callback duration; copy into a queue to retain them. False ends
  // reading.
  using OnMessage = std::function<bool(const ReplayInput&)>;
  // Called exactly once after reading ends, including after errors or Stop().
  // It runs on the reader thread, must not throw, and must not call Join().
  using OnFinished = std::function<void(Completion)>;

  TcpFeedTransport(transport::TcpConnection& connection, FeedRole role);
  ~TcpFeedTransport();

  TcpFeedTransport(const TcpFeedTransport&) = delete;
  TcpFeedTransport& operator=(const TcpFeedTransport&) = delete;

  // Start and Join are owner-thread operations. Instances start only once.
  // Starting after Stop is allowed and produces immediate completion, allowing
  // the session to handle a peer disconnect during startup of the two readers.
  void Start(OnMessage on_message, OnFinished on_finished);

  // May be called from any thread, including a completion callback. Cancels
  // recv without closing the connection's write side; does not join the worker.
  // The owner must also release any blocked OnMessage callback (queue wait).
  void Stop() noexcept;
  void Join();

 private:
  void ReadLoop(const OnMessage& on_message, std::size_t& message_count);

  transport::TcpConnection& connection_;
  FeedRole role_;
  std::atomic<bool> stop_requested_{false};
  bool started_ = false;
  std::thread reader_;
};

}  // namespace slipstream::session

#endif  // SLIPSTREAM_TCP_FEED_TRANSPORT_H
