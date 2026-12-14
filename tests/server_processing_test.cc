#include <gtest/gtest.h>
#include <session/replay_sync.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>

#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

extern char** environ;

namespace {
using namespace slipstream;
using namespace std::chrono_literals;

// Reserve both ports simultaneously so the OS chooses distinct ports.
std::array<std::uint16_t, 2> AvailablePorts() {
  std::array<transport::Fd, 2> reservations;
  std::array<std::uint16_t, 2> ports{};
  for (std::size_t i = 0; i < ports.size(); ++i) {
    reservations[i] = transport::Fd{socket(AF_INET, SOCK_STREAM, 0)};
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(reservations[i].get(), reinterpret_cast<sockaddr*>(&address),
             sizeof(address)) < 0) {
      throw std::system_error(errno, std::generic_category(), "Test bind");
    }
    socklen_t size = sizeof(address);
    if (getsockname(reservations[i].get(),
                    reinterpret_cast<sockaddr*>(&address), &size) < 0) {
      throw std::system_error(errno, std::generic_category(), "Test port");
    }
    ports[i] = ntohs(address.sin_port);
  }
  return ports;
}

class ServerProcess {
 public:
  explicit ServerProcess(const std::array<std::uint16_t, 2>& ports,
                         unsigned window_ms = 60000) {
    Start({SLIPSTREAM_SERVER_PATH,
           "--symbol",
           "SYNTH1",
           "--max-quantity",
           "500",
           "--participation-cap",
           "0.15",
           "--vwap-window-ms",
           std::to_string(window_ms),
           "--band-bps",
           "25",
           "--transport",
           "tcp",
           "--md-host",
           "127.0.0.1",
           "--md-port",
           std::to_string(ports[0]),
           "--oe-host",
           "127.0.0.1",
           "--oe-port",
           std::to_string(ports[1])});
  }

  explicit ServerProcess(std::vector<std::string> arguments) {
    Start(std::move(arguments));
  }

  void Start(std::vector<std::string> args) {
    char path[] = "/tmp/slipstream-processing-XXXXXX";
    transport::Fd log{mkstemp(path)};
    if (log.get() < 0) {
      throw std::runtime_error("Cannot create test log");
    }
    log_path_ = path;
    std::vector<char*> argv;
    for (auto& arg : args) {
      argv.push_back(arg.data());
    }
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, log.get(), STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, log.get(), STDERR_FILENO);
    const int result =
        posix_spawn(&pid_, argv[0], &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (result != 0) {
      unlink(log_path_.c_str());
      throw std::system_error(result, std::generic_category(), "Start server");
    }
  }

  ~ServerProcess() {
    if (pid_ > 0) {
      kill(pid_, SIGKILL);
      int status;
      while (waitpid(pid_, &status, 0) < 0 && errno == EINTR) {
      }
    }
    unlink(log_path_.c_str());
  }

  std::string Output() const {
    std::ifstream log{log_path_};
    return {std::istreambuf_iterator<char>{log}, {}};
  }

  bool WaitForText(std::string_view text) const {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    do {
      if (Output().find(text) != std::string::npos) {
        return true;
      }
      std::this_thread::sleep_for(5ms);
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
  }

  int Finish() {
    auto exited = std::async(std::launch::async, [pid = pid_] {
      int status = 0;
      pid_t result;
      do {
        result = waitpid(pid, &status, 0);
      } while (result < 0 && errno == EINTR);
      return result < 0 ? -1 : status;
    });
    const bool timed_out = exited.wait_for(5s) != std::future_status::ready;
    if (timed_out) {
      kill(pid_, SIGKILL);
    }
    const int status = exited.get();
    pid_ = -1;
    if (timed_out) {
      throw std::runtime_error("Server did not stop: " + Output());
    }
    return status >= 0 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
  }

 private:
  pid_t pid_ = -1;
  std::string log_path_;
};

constexpr Symbol kSymbol{'S', 'Y', 'N', 'T', 'H', '1'};

TEST(ServerStartup, RejectsUnsupportedTransportBeforeListening) {
  ServerProcess server{std::vector<std::string>{
      SLIPSTREAM_SERVER_PATH, "--transport", "grpc", "--symbol", "SYNTH1",
      "--max-quantity", "500", "--vwap-window-ms", "100", "--md-host",
      "127.0.0.1", "--md-port", "14200", "--oe-host", "127.0.0.1", "--oe-port",
      "14300"}};
  EXPECT_EQ(server.Finish(), 1) << server.Output();
  EXPECT_NE(server.Output().find("Only TCP transport is supported"),
            std::string::npos);
}

TEST(ServerStartup, UsesConfiguredListenerAddress) {
  ServerProcess server{std::vector<std::string>{
      SLIPSTREAM_SERVER_PATH, "--transport", "tcp", "--symbol", "SYNTH1",
      "--max-quantity", "500", "--vwap-window-ms", "100", "--md-host",
      "invalid-address", "--md-port", "14200", "--oe-host", "127.0.0.1",
      "--oe-port", "14300"}};
  EXPECT_EQ(server.Finish(), 1) << server.Output();
  EXPECT_NE(server.Output().find("MD listen"), std::string::npos);
}

class ServerProcessing : public testing::Test {
 protected:
  virtual unsigned WindowMs() const { return 60000; }

  void SetUp() override {
    const auto ports = AvailablePorts();
    server = std::make_unique<ServerProcess>(ports, WindowMs());
    md.emplace(Connect(ports[0]));
    oe.emplace(Connect(ports[1]));
    session::FramedConnection md_frames{*md};
    session::FramedConnection oe_frames{*oe};
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    const synchronization::Ready ready{1, 1234};
    md_frames.WriteFrame(ready, deadline);
    oe_frames.WriteFrame(ready, deadline);
    const auto md_start = md_frames.ReadFrame<synchronization::Start>(deadline);
    const auto oe_start = oe_frames.ReadFrame<synchronization::Start>(deadline);
    ASSERT_EQ(md_start.run_id, oe_start.run_id);
    md_frames.WriteFrame(synchronization::StartAck{md_start.run_id}, deadline);
    oe_frames.WriteFrame(synchronization::StartAck{oe_start.run_id}, deadline);
    std::this_thread::sleep_until(
        std::chrono::sys_time<std::chrono::nanoseconds>{
            std::chrono::nanoseconds{md_start.start_at_unix_ns}});
    ASSERT_TRUE(server->WaitForText("Running Engine")) << server->Output();
  }

  static transport::TcpConnection Connect(std::uint16_t port) {
    auto result = transport::TcpConnection::Connect({"127.0.0.1", port});
    if (!result) {
      throw std::system_error(result.error(), "Connect test client");
    }
    return std::move(*result);
  }

  template <std::size_t BodySize, typename T>
  static void Send(transport::TcpConnection& connection, const T& message) {
    std::array<std::byte, frame::kFrameHeaderSize + BodySize> bytes{};
    if (!encoder::Encode(message, bytes)) {
      throw std::runtime_error("Test encode");
    }
    auto result =
        connection.SendAll(bytes, std::chrono::steady_clock::now() + 5s);
    if (!result) {
      throw std::system_error(result.error(), "Test send");
    }
  }

  void Quote(TimestampNs ts, Price bid, Quantity bid_qty, Price ask,
             Quantity ask_qty) {
    Send<frame::kQuoteBodySize>(
        *md, market_data::Quote{kSymbol, ts, bid_qty, bid, ask_qty, ask});
  }

  // Destroy client connections before the process guard on failed assertions.
  std::unique_ptr<ServerProcess> server;
  std::optional<transport::TcpConnection> md;
  std::optional<transport::TcpConnection> oe;
};

TEST_F(ServerProcessing, ProcessesBurstsAndOwnFillsBeforeWarmup) {
  Quote(1, 990000, 10, 1010000, 40);
  for (std::uint64_t i = 2; i <= 1025; ++i) {
    Quote(i, 990000, 10, 1050000, 60);
    Send<frame::kTradeBodySize>(
        *oe,
        market_data::Trade{kSymbol, i, 25, 1020000, market_data::Aggressor::Buy,
                           static_cast<std::int64_t>(i)});
  }
  Quote(1026, 1020000, 25, 1050000, 60);
  // FIFO markers ensure both input streams have been consumed before closing.
  Send<frame::kHeartbeatBodySize>(*md, market_data::Heartbeat{2001});
  Send<frame::kHeartbeatBodySize>(*oe, market_data::Heartbeat{2002});
  Send<8>(*md, synchronization::Progress{3000});
  Send<8>(*oe, synchronization::Progress{3000});
  ASSERT_TRUE(server->WaitForText("HEARTBEAT::timestamp=2001"));
  ASSERT_TRUE(server->WaitForText("HEARTBEAT::timestamp=2002"));
  md->Shutdown();
  EXPECT_EQ(server->Finish(), 0) << server->Output();
  EXPECT_NE(server->Output().find("executed qty        40"), std::string::npos);
  EXPECT_NE(server->Output().find("deferred assessments 1024"),
            std::string::npos);
  EXPECT_NE(server->Output().find("Processed 1026 quotes; generated 0 market "
                                  "trades; processed 1024 intents"),
            std::string::npos);
}

TEST_F(ServerProcessing, MdDisconnectWakesIdleEngineAndOtherReader) {
  md->Shutdown();
  EXPECT_EQ(server->Finish(), 0) << server->Output();
  EXPECT_NE(server->Output().find("Processed 0 quotes"), std::string::npos);
}

TEST_F(ServerProcessing, OeDisconnectWakesIdleEngineAndOtherReader) {
  oe->Shutdown();
  EXPECT_EQ(server->Finish(), 0) << server->Output();
  EXPECT_NE(server->Output().find("Processed 0 quotes"), std::string::npos);
}

TEST_F(ServerProcessing, MdCompletionDrainsItsPublishedQuotes) {
  Send<8>(*oe, synchronization::Progress{2000});
  for (TimestampNs i = 1; i <= 1024; ++i) {
    Quote(i, 990000, 10, 1010000, 40);
  }
  // EOF follows the bytes on the MD stream. OE stays connected and idle.
  md->Shutdown();
  EXPECT_EQ(server->Finish(), 0) << server->Output();
  EXPECT_NE(
      server->Output().find("Processed 1024 quotes; generated 0 market trades"),
      std::string::npos);
}

TEST_F(ServerProcessing, EngineErrorStopsReadersAndReportsFailure) {
  Send<8>(*oe, synchronization::Progress{2000});
  Quote(10, 990000, 10, 1010000, 40);
  Quote(9, 990000, 10, 1010000, 40);
  EXPECT_EQ(server->Finish(), 1) << server->Output();
  EXPECT_NE(server->Output().find("Quote timestamps decrease"),
            std::string::npos);
}

TEST_F(ServerProcessing, ReaderErrorWakesIdleEngineAndReportsFailure) {
  // Unknown message type: valid header size, rejected before body decoding.
  const std::array<std::byte, 4> header{std::byte{0}, std::byte{0},
                                        std::byte{255}, std::byte{1}};
  ASSERT_TRUE(md->SendAll(header));
  EXPECT_EQ(server->Finish(), 1) << server->Output();
  EXPECT_NE(server->Output().find("Unknown frame type"), std::string::npos);
}

class WarmServerProcessing : public ServerProcessing {
 protected:
  unsigned WindowMs() const override { return 1; }
};

TEST_F(WarmServerProcessing,
       OrdersArrivingAfterLaterQuotesStillFillInEventOrder) {
  for (TimestampNs t = 1; t < 10; ++t) {
    Quote(t, 900000, 0, 1000000, 1000);
  }
  Quote(1'000'001, 1000000, 1000, 1100000, 100);
  Quote(1'000'002, 900000, 100, 990000, 20);
  // Send this later quote BEFORE the earlier intent over the other socket.
  Quote(1'000'004, 900000, 100, 980000, 10);
  Send<8>(*md, synchronization::Progress{2'000'000});
  Send<frame::kTradeBodySize>(
      *oe, market_data::Trade{kSymbol, 1'000'003, 30, 990000,
                              market_data::Aggressor::Buy, 42});
  Send<frame::kTradeBodySize>(
      *oe, market_data::Trade{kSymbol, 1'000'005, 501, 990000,
                              market_data::Aggressor::Buy, 43});
  Send<8>(*oe, synchronization::Progress{2'000'000});
  session::FramedConnection replies{*oe};
  std::vector<order_entry::OrderEntryMessage> received;
  for (int i = 0; i < 6; ++i) {
    auto bytes = replies.Read(std::chrono::steady_clock::now() + 5s);
    ASSERT_TRUE(bytes);
    order_entry::OrderEntryMessage message;
    ASSERT_TRUE(decoder::Decode(*bytes, message));
    received.push_back(message);
  }
  EXPECT_EQ(std::get<order_entry::NewOrder>(received[0]).status,
            order_entry::Status::Accepted);
  EXPECT_EQ(std::get<order_entry::NewOrder>(received[0]).trade_id, 42);
  EXPECT_EQ(std::get<order_entry::ExecReport>(received[1]).status, 0);
  EXPECT_EQ(std::get<order_entry::ExecReport>(received[2]).status, 2);
  EXPECT_EQ(std::get<order_entry::ExecReport>(received[2]).filled_qty, 20u);
  EXPECT_EQ(std::get<order_entry::ExecReport>(received[3]).status, 1);
  EXPECT_EQ(std::get<order_entry::ExecReport>(received[3]).filled_qty, 30u);
  EXPECT_EQ(std::get<order_entry::ExecReport>(received[3]).avg_px, 990000);
  EXPECT_EQ(std::get<order_entry::NewOrder>(received[4]).status,
            order_entry::Status::Rejected);
  EXPECT_EQ(std::get<order_entry::ExecReport>(received[5]).status, 0);
  EXPECT_EQ(std::get<order_entry::ExecReport>(received[5]).reason_code, 3);
  md->ShutdownWrite();
  EXPECT_EQ(server->Finish(), 0) << server->Output();
  EXPECT_NE(server->Output().find("executed qty        30"), std::string::npos);
}

TEST_F(WarmServerProcessing, WarmupFillReportsFollowRejectedAssessmentOverTcp) {
  Quote(1, 900000, 0, 1000000, 100);
  Send<frame::kTradeBodySize>(
      *oe, market_data::Trade{kSymbol, 2, 30, 1000000,
                              market_data::Aggressor::Buy, 42});
  Send<8>(*oe, synchronization::Progress{2'000'000});
  for (TimestampNs t = 3; t <= 11; ++t) {
    Quote(t, 900000, 0, 1100000, 100);
  }
  Send<frame::kHeartbeatBodySize>(*md, market_data::Heartbeat{1'000'001});
  Send<8>(*md, synchronization::Progress{2'000'000});

  session::FramedConnection replies{*oe};
  const auto deadline = std::chrono::steady_clock::now() + 5s;
  const auto decision = replies.ReadFrame<order_entry::NewOrder>(deadline);
  EXPECT_EQ(decision.status, order_entry::Status::Rejected);
  EXPECT_EQ(decision.trade_id, 42);
  EXPECT_EQ(decision.ts_ns, 1'000'001u);
  const auto ack = replies.ReadFrame<order_entry::ExecReport>(deadline);
  EXPECT_EQ(ack.client_order_id, decision.client_order_id);
  EXPECT_EQ(ack.status, 0);
  EXPECT_EQ(ack.reason_code, 5);
  EXPECT_EQ(ack.ts_ns, 2u);
  const auto fill = replies.ReadFrame<order_entry::ExecReport>(deadline);
  EXPECT_EQ(fill.client_order_id, decision.client_order_id);
  EXPECT_EQ(fill.status, 1);
  EXPECT_EQ(fill.filled_qty, 30u);
  EXPECT_EQ(fill.avg_px, 1000000);
  EXPECT_EQ(fill.ts_ns, 2u);

  md->ShutdownWrite();
  EXPECT_EQ(server->Finish(), 0) << server->Output();
  EXPECT_NE(server->Output().find("executed qty        30"), std::string::npos);
  EXPECT_NE(server->Output().find("accepted/rejected   0/1"),
            std::string::npos);
  EXPECT_NE(server->Output().find("deferred assessments 0"), std::string::npos);
}

TEST(ReplayProcesses, RealClientsSendProgressAndReceiveFinalDecisions) {
  char path[] = "/tmp/slipstream-replay-XXXXXX";
  transport::Fd csv_fd{mkstemp(path)};
  ASSERT_GE(csv_fd.get(), 0);

  struct Cleanup {
    const char* path;

    ~Cleanup() { unlink(path); }
  } cleanup{path};

  {
    std::ofstream csv{path};
    for (int i = 0; i < 20; ++i) {
      csv << "# fixture\n";
    }
    csv << "Timestamp,Type,Symbol,BidPrice,BidQty,AskPrice,AskQty,Price,Qty,"
           "Aggressor,ID\n";
    for (int i = 0; i < 9; ++i) {
      csv << "09:30:00.000,Q,SYNTH1,90,0,100,1000,,,,\n";
    }
    csv << "09:30:00.100,Q,SYNTH1,100,1000,110,100,,,,\n"
        << "09:30:00.101,Q,SYNTH1,90,100,99,20,,,,\n"
        << "09:30:00.102,T,SYNTH1,,,,,99,30,B,42\n"
        << "09:30:00.103,Q,SYNTH1,90,100,98,10,,,,\n"
        << "09:30:00.150,T,SYNTH1,,,,,99,501,B,43\n"
        << "09:30:00.200,Q,SYNTH1,90,100,110,100,,,,\n"
        << "09:30:00.300,T,SYNTH1,,,,,99,1,B,44\n";
  }
  const auto ports = AvailablePorts();
  ServerProcess server{ports, 100};
  const auto dir = std::filesystem::path{SLIPSTREAM_SERVER_PATH}.parent_path();
  ServerProcess md{std::vector<std::string>{
      (dir / "market_data_client").string(), "--csv", path, "--host",
      "127.0.0.1", "--port", std::to_string(ports[0])}};
  ServerProcess oe{std::vector<std::string>{
      (dir / "order_entry_client").string(), "--csv", path, "--host",
      "127.0.0.1", "--port", std::to_string(ports[1])}};
  EXPECT_EQ(server.Finish(), 0) << server.Output();
  EXPECT_EQ(md.Finish(), 0) << md.Output();
  EXPECT_EQ(oe.Finish(), 0) << oe.Output();
  EXPECT_NE(oe.Output().find("exec_status=1 cumulative_qty=30"),
            std::string::npos)
      << oe.Output();
  EXPECT_NE(oe.Output().find("decision=R trade_id=43"), std::string::npos)
      << oe.Output();
  EXPECT_NE(server.Output().find("executed qty        30"), std::string::npos);
}
}  // namespace
