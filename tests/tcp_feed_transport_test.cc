#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <session/tcp_feed_transport.h>
#include <slipstream/codec/encoder.h>
#include <slipstream/order_entry.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <transport/fd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace slipstream;
using namespace std::chrono_literals;
using session::FeedRole;
using session::ReplayInput;
using session::TcpFeedTransport;

constexpr Symbol kSymbol{'S', 'Y', 'N', 'T', 'H', '1'};
constexpr market_data::Quote kQuote{kSymbol, 10, 20, 100, 30, 101};
constexpr market_data::Trade kTrade{
    kSymbol, 11, 5, 101, market_data::Aggressor::Buy, 42};

template <std::size_t BodySize, typename Message>
auto Encode(const Message& message) {
  std::array<std::byte, frame::kFrameHeaderSize + BodySize> bytes{};
  if (!encoder::Encode(message, bytes)) {
    throw std::runtime_error("Cannot encode test message");
  }

  return bytes;
}

class TcpFeedTransportTest : public testing::Test {
 protected:
  void SetUp() override {
    // Keep the ephemeral-port listener open through connect/accept, avoiding
    // the race introduced by releasing a port reservation before listening.
    transport::Fd listener{socket(AF_INET, SOCK_STREAM, 0)};
    ASSERT_GE(listener.get(), 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ASSERT_EQ(bind(listener.get(), reinterpret_cast<sockaddr*>(&address),
                   sizeof(address)),
              0);
    ASSERT_EQ(listen(listener.get(), 1), 0);

    socklen_t size = sizeof(address);
    ASSERT_EQ(getsockname(listener.get(), reinterpret_cast<sockaddr*>(&address),
                          &size),
              0);
    auto connected = transport::TcpConnection::Connect(
        {"127.0.0.1", ntohs(address.sin_port)});
    ASSERT_TRUE(connected.has_value());
    connection_.emplace(std::move(*connected));
    peer_ = transport::Fd{accept(listener.get(), nullptr, nullptr)};
    ASSERT_GE(peer_.get(), 0);

    const timeval timeout{2, 0};
    ASSERT_EQ(setsockopt(peer_.get(), SOL_SOCKET, SO_RCVTIMEO, &timeout,
                         sizeof(timeout)),
              0);
  }

  void TearDown() override {
    if (feed_) {
      feed_->Stop();
      feed_->Join();
    }
  }

  void Start(FeedRole role = FeedRole::MarketData,
             TcpFeedTransport::OnMessage on_message = {}) {
    if (!feed_) {
      feed_ = std::make_unique<TcpFeedTransport>(*connection_, role);
    }
    if (!on_message) {
      on_message = [this](const ReplayInput& input) {
        callback_thread_ = std::this_thread::get_id();
        messages_.push_back(input);
        return true;
      };
    }

    feed_->Start(std::move(on_message),
                 [this](TcpFeedTransport::Completion result) {
                   ++completion_count_;
                   completed_.set_value(std::move(result));
                 });
  }

  void Send(std::span<const std::byte> bytes) {
    while (!bytes.empty()) {
      const auto sent = send(peer_.get(), bytes.data(), bytes.size(), 0);
      if (sent < 0 && errno == EINTR) {
        continue;
      }
      if (sent <= 0) {
        throw std::runtime_error("Cannot send test bytes");
      }
      bytes = bytes.subspan(static_cast<std::size_t>(sent));
    }
  }

  TcpFeedTransport::Completion Finish() {
    if (completion_.wait_for(2s) != std::future_status::ready) {
      feed_->Stop();
      feed_->Join();
      throw std::runtime_error("Feed did not complete before deadline");
    }

    auto result = completion_.get();
    feed_->Join();
    EXPECT_EQ(completion_count_, 1u);
    return result;
  }

  transport::Fd peer_;
  std::optional<transport::TcpConnection> connection_;
  std::vector<ReplayInput> messages_;
  std::thread::id callback_thread_;
  std::size_t completion_count_ = 0;
  std::promise<TcpFeedTransport::Completion> completed_;
  std::future<TcpFeedTransport::Completion> completion_{
      completed_.get_future()};
  std::unique_ptr<TcpFeedTransport> feed_;
};

TEST_F(TcpFeedTransportTest, ReassemblesFragmentsAndDeliversFramesInOrder) {
  Start();
  const auto quote = Encode<frame::kQuoteBodySize>(kQuote);
  Send(std::span{quote}.first(2));
  EXPECT_EQ(completion_.wait_for(20ms), std::future_status::timeout);

  const auto progress = Encode<synchronization::Progress::kBodySize>(
      synchronization::Progress{20});
  const auto heartbeat =
      Encode<frame::kHeartbeatBodySize>(market_data::Heartbeat{20});
  std::vector<std::byte> remaining(quote.begin() + 2, quote.end());
  remaining.insert(remaining.end(), progress.begin(), progress.end());
  remaining.insert(remaining.end(), heartbeat.begin(), heartbeat.end());
  Send(remaining);
  ASSERT_EQ(shutdown(peer_.get(), SHUT_WR), 0);

  const auto result = Finish();
  EXPECT_FALSE(result.error);
  EXPECT_EQ(result.message_count, 1u);
  EXPECT_NE(callback_thread_, std::this_thread::get_id());
  ASSERT_EQ(messages_.size(), 3u);
  const auto& decoded = std::get<market_data::Quote>(
      std::get<market_data::MarketDataMessage>(messages_[0]));
  EXPECT_EQ(decoded.symbol, kSymbol);
  EXPECT_EQ(decoded.bid_px, 100);
  EXPECT_EQ(decoded.ask_qty, 30u);
  EXPECT_EQ(std::get<synchronization::Progress>(messages_[1]).next_ts_ns, 20u);
  EXPECT_EQ(std::get<market_data::Heartbeat>(
                std::get<market_data::MarketDataMessage>(messages_[2]))
                .ts_ns,
            20u);
}

TEST_F(TcpFeedTransportTest, OrderEntryDeliversIntentsAndRejectsServerReplies) {
  Start(FeedRole::OrderEntry);
  const auto trade = Encode<frame::kTradeBodySize>(kTrade);
  const auto reply = Encode<frame::kExecReportBodySize>(
      order_entry::ExecReport{1, 12, 0, 0, 0, 0});
  std::vector<std::byte> bytes(trade.begin(), trade.end());
  bytes.insert(bytes.end(), reply.begin(), reply.end());
  Send(bytes);

  const auto result = Finish();
  ASSERT_TRUE(result.error);
  EXPECT_THROW(std::rethrow_exception(result.error), std::runtime_error);
  EXPECT_EQ(result.message_count, 1u);
  ASSERT_EQ(messages_.size(), 1u);
  EXPECT_EQ(std::get<market_data::Trade>(
                std::get<market_data::MarketDataMessage>(messages_[0]))
                .id,
            42);
}

TEST_F(TcpFeedTransportTest, MarketDataRejectsTradeFrames) {
  Start();
  Send(Encode<frame::kTradeBodySize>(kTrade));

  const auto result = Finish();
  EXPECT_TRUE(result.error);
  EXPECT_EQ(result.message_count, 0u);
  EXPECT_TRUE(messages_.empty());
}

TEST_F(TcpFeedTransportTest, ReportsTruncatedFramesInsteadOfCleanEof) {
  Start();
  const auto quote = Encode<frame::kQuoteBodySize>(kQuote);
  Send(std::span{quote}.first(frame::kFrameHeaderSize + 1));
  ASSERT_EQ(shutdown(peer_.get(), SHUT_WR), 0);

  const auto result = Finish();
  EXPECT_TRUE(result.error);
  EXPECT_EQ(result.message_count, 0u);
  EXPECT_TRUE(messages_.empty());
}

TEST_F(TcpFeedTransportTest, CloseCompletesWithoutPublishingLaterFrames) {
  Start();
  const auto quote = Encode<frame::kQuoteBodySize>(kQuote);
  const auto close = Encode<frame::kSessionControlBodySize>(
      market_data::SessionControl{11, market_data::SessionState::Close});
  std::vector<std::byte> bytes(quote.begin(), quote.end());
  bytes.insert(bytes.end(), close.begin(), close.end());
  bytes.insert(bytes.end(), quote.begin(), quote.end());
  Send(bytes);

  const auto result = Finish();
  EXPECT_FALSE(result.error);
  EXPECT_EQ(result.message_count, 1u);
  EXPECT_EQ(messages_.size(), 1u);
}

TEST_F(TcpFeedTransportTest, StopUnblocksReceiveAndPreservesWriteSide) {
  Start();
  EXPECT_EQ(completion_.wait_for(20ms), std::future_status::timeout);
  feed_->Stop();
  feed_->Stop();

  const auto result = Finish();
  EXPECT_FALSE(result.error);
  EXPECT_TRUE(messages_.empty());

  const auto reply =
      Encode<frame::kHeartbeatBodySize>(market_data::Heartbeat{99});
  ASSERT_TRUE(
      connection_->SendAll(reply, std::chrono::steady_clock::now() + 2s));
  std::array<std::byte, frame::kFrameHeaderSize + frame::kHeartbeatBodySize>
      received{};
  std::size_t offset = 0;
  while (offset < received.size()) {
    const auto count = recv(peer_.get(), received.data() + offset,
                            received.size() - offset, 0);
    if (count < 0 && errno == EINTR) {
      continue;
    }
    ASSERT_GT(count, 0);
    offset += static_cast<std::size_t>(count);
  }
  EXPECT_EQ(received, reply);
}

TEST_F(TcpFeedTransportTest, StopBeforeStartStillPublishesCompletion) {
  feed_ =
      std::make_unique<TcpFeedTransport>(*connection_, FeedRole::MarketData);
  feed_->Stop();
  Start();

  const auto result = Finish();
  EXPECT_FALSE(result.error);
  EXPECT_EQ(result.message_count, 0u);
  EXPECT_TRUE(messages_.empty());
}

TEST_F(TcpFeedTransportTest, CallbackCanEndReadingAndTransportCannotRestart) {
  Start(FeedRole::MarketData, [this](const ReplayInput& input) {
    messages_.push_back(input);
    return false;
  });
  Send(Encode<frame::kQuoteBodySize>(kQuote));

  const auto result = Finish();
  EXPECT_FALSE(result.error);
  EXPECT_EQ(result.message_count, 1u);
  EXPECT_EQ(messages_.size(), 1u);
  EXPECT_THROW(Start(), std::logic_error);
}

TEST_F(TcpFeedTransportTest, CallbackExceptionsReachCompletion) {
  Start(FeedRole::MarketData, [](const ReplayInput&) -> bool {
    throw std::runtime_error("Consumer failed");
  });
  Send(Encode<frame::kQuoteBodySize>(kQuote));

  const auto result = Finish();
  ASSERT_TRUE(result.error);
  EXPECT_THROW(std::rethrow_exception(result.error), std::runtime_error);
  EXPECT_EQ(result.message_count, 1u);
}

}  // namespace
