#include <gtest/gtest.h>
#include <slipstream/codec/decoder.h>
#include <slipstream/market_data.h>
#include <slipstream/order_entry.h>

#include <cstddef>
#include <expected>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace slipstream::test {
using decoder::Decode;
using decoder::DecodeError;

using market_data::Heartbeat;
using market_data::MarketDataMessage;
using market_data::Quote;
using market_data::SessionControl;
using market_data::Trade;

using order_entry::NewOrder;

namespace {
std::vector<std::byte> HexBytes(std::string_view text) {
  std::istringstream input{std::string{text}};
  std::vector<std::byte> bytes;
  unsigned int itr;
  while (input >> std::hex >> itr) {
    if (itr > 0xFF) {
      throw std::invalid_argument{"Hex byte exceeds 0xFF"};
    }
    bytes.push_back(static_cast<std::byte>(itr));
  }

  if (!input.eof()) {
    throw std::invalid_argument{"Invalid hex byte string"};
  }

  return bytes;
}

void ExpectEqual(const Quote& a, const Quote& b) {
  EXPECT_EQ(a.symbol, b.symbol);
  EXPECT_EQ(a.ts_ns, b.ts_ns);
  EXPECT_EQ(a.bid_qty, b.bid_qty);
  EXPECT_EQ(a.bid_px, b.bid_px);
  EXPECT_EQ(a.ask_qty, b.ask_qty);
  EXPECT_EQ(a.ask_px, b.ask_px);
}

void ExpectEqual(const Trade& a, const Trade& b) {
  EXPECT_EQ(a.symbol, b.symbol);
  EXPECT_EQ(a.ts_ns, b.ts_ns);
  EXPECT_EQ(a.qty, b.qty);
  EXPECT_EQ(a.px, b.px);
  EXPECT_EQ(a.aggressor, b.aggressor);
  EXPECT_EQ(a.id, b.id);
}

void ExpectEqual(const Heartbeat& a, const Heartbeat& b) {
  EXPECT_EQ(a.ts_ns, b.ts_ns);
}

void ExpectEqual(const SessionControl& a, const SessionControl& b) {
  EXPECT_EQ(a.ts_ns, b.ts_ns);
  EXPECT_EQ(a.state, b.state);
}

void ExpectEqual(const NewOrder& a, const NewOrder& b) {
  EXPECT_EQ(a.client_order_id, b.client_order_id);
  EXPECT_EQ(a.symbol, b.symbol);
  EXPECT_EQ(a.status, b.status);
  EXPECT_EQ(a.ts_ns, b.ts_ns);
  EXPECT_EQ(a.trade_id, b.trade_id);
  EXPECT_EQ(a.side, b.side);
  EXPECT_EQ(a.qty, b.qty);
  EXPECT_EQ(a.limit_px, b.limit_px);
}
}  // namespace

struct MarketDataDecodeTestCase {
  std::string name;
  std::vector<std::byte> byte_buffer;
  MarketDataMessage expected;
};

TEST(OrderEntryDecoder, DecodesRejectedNewOrderFromWireBytes) {
  const auto bytes = HexBytes(
      "32 00 0A 01 "                          // 50-byte NewOrder body.
      "2A 00 00 00 00 00 00 00 "              // Order ID 42.
      "53 59 4E 54 48 31 00 00 00 00 00 00 "  // SYNTH1.
      "52 "                                   // Rejected assessment.
      "D2 04 00 00 00 00 00 00 "              // Timestamp 1234.
      "1C 00 00 00 00 00 00 00 "              // Trade ID 28.
      "53 "                                   // Sell.
      "19 00 00 00 "                          // Quantity 25.
      "E8 03 00 00 00 00 00 00");             // Limit price 1000 ticks.
  order_entry::OrderEntryMessage message;
  ASSERT_TRUE(Decode(bytes, message));
  ASSERT_TRUE(std::holds_alternative<NewOrder>(message));
  const NewOrder expected{42,
                          {'S', 'Y', 'N', 'T', 'H', '1'},
                          order_entry::Status::Rejected,
                          1234,
                          28,
                          order_entry::Side::Sell,
                          25,
                          1000};
  ExpectEqual(std::get<NewOrder>(message), expected);
}

class DecoderTest : public ::testing::TestWithParam<MarketDataDecodeTestCase> {
};

TEST_P(DecoderTest, ProducesExpectedMarketDataMessage) {
  const MarketDataDecodeTestCase& test_case = GetParam();
  std::visit(
      [&](const auto& expected) {
        using Message = std::decay_t<decltype(expected)>;
        Message out{};
        const std::expected<bool, DecodeError> result =
            Decode(test_case.byte_buffer, out);
        ASSERT_TRUE(result.has_value())
            << test_case.name
            << ":: Failed with error: " << decoder::to_string(result.error());
        ASSERT_TRUE(*result);
        ExpectEqual(out, expected);
      },
      test_case.expected);
}

INSTANTIATE_TEST_SUITE_P(
    DecodeMarketDataMessage, DecoderTest,
    ::testing::Values(
        MarketDataDecodeTestCase{
            .name = "DecodeQuote",
            .byte_buffer = HexBytes(
                "2C 00 01 01 "                          // Frame header.
                "41 41 50 4C 00 00 00 00 00 00 00 00 "  // Symbol: AAPL.
                "D2 04 00 00 00 00 00 00 "              // Timestamp: 1234.
                "0A 00 00 00 "                          // Bid quantity: 10.
                "C8 00 00 00 00 00 00 00 "              // Bid price: 200.
                "2C 01 00 00 "                          // Ask quantity: 300.
                "CD 00 00 00 00 00 00 00"),             // Ask price: 205.
            .expected = Quote{.symbol = {'A', 'A', 'P', 'L'},
                              .ts_ns = 1234,
                              .bid_qty = 10,
                              .bid_px = 200,
                              .ask_qty = 300,
                              .ask_px = 205},
        },
        MarketDataDecodeTestCase{
            .name = "DecodeTrade",
            .byte_buffer = HexBytes(
                "29 00 02 01 "                          // Frame header.
                "47 4F 4F 47 00 00 00 00 00 00 00 00 "  // Symbol: GOOG.
                "37 15 00 00 00 00 00 00 "              // Timestamp: 5431.
                "0A 00 00 00 "                          // Quantity: 10.
                "64 00 00 00 00 00 00 00 "              // Price: 100.
                "42 "                                   // Aggressor: B.
                "78 4D 00 00 00 00 00 00"),             // ID: 19832.
            .expected = Trade{.symbol = {'G', 'O', 'O', 'G'},
                              .ts_ns = 5431,
                              .qty = 10,
                              .px = 100,
                              .aggressor = market_data::Aggressor::Buy,
                              .id = 19832},
        },
        MarketDataDecodeTestCase{
            .name = "DecodeHeartbeat",
            .byte_buffer = HexBytes(
                "08 00 03 01 "               // Frame header.
                "37 15 00 00 00 00 00 00"),  // Timestamp: 5431.
            .expected = Heartbeat{.ts_ns = 5431},
        },
        MarketDataDecodeTestCase{
            .name = "DecodeSessionControl",
            .byte_buffer = HexBytes(
                "09 00 04 01 "              // Frame header.
                "37 15 00 00 00 00 00 00 "  // Timestamp: 5431.
                "01"),                      // Session state: Halt.
            .expected =
                SessionControl{.ts_ns = 5431,
                               .state = market_data::SessionState::Halt},
        }),
    [](const ::testing::TestParamInfo<MarketDataDecodeTestCase>& info) {
      return info.param.name;
    });

}  // namespace slipstream::test
