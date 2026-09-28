#include <gtest/gtest.h>
#include <slipstream/wire/encoder.h>
#include <slipstream/wire/market_data.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <iostream>
#include <span>
#include <string>

namespace slipstream::test {

using encoder::EncodeError;
using encoder::EncodeHeartbeat;
using encoder::EncodeQuote;
using encoder::EncodeSessionControl;
using encoder::EncodeTrade;
using market_data::MarketDataMessage;
using market_data::Quote;

struct EncodeTestCase {
  std::string name;
  shared::MessageType message_type;
  MarketDataMessage market_data_message;
  std::span<std::byte> expected;
};

/*
 *
struct DecodeTestCase {
    std::string name;
    std::span<std::byte> expected;
    MarketDataMessage expected_market_data_message;
    shared::FrameHeader expected_frame_header;
  };
 */

class EncoderTest : public testing::TestWithParam<EncodeTestCase> {};
TEST_F(EncoderTest, EncodeTest) {
  const EncodeTestCase& test_case = GetParam();
  std::vector<std::byte> out(test_case.expected.size());

  std::expected<std::size_t, EncodeError> result;
  // TODO: add other message types here as new test cases are added
  switch (test_case.message_type) {
    case shared::MessageType::Quote:
      result = EncodeQuote(std::get<Quote>(test_case.market_data_message), out);
      break;
    default:
      std::cerr << "Unknown message type: "
                << static_cast<uint8_t>(test_case.message_type) << std::endl;
      break;
  }

  ASSERT_TRUE(result.has_value());
  ASSERT_EQ(*result, test_case.expected.size());
  ASSERT_TRUE(std::ranges::equal(out, test_case.expected));
}

INSTANTIATE_TEST_SUITE_P(
    MergeBinaryTreesCases, MergeBinaryTreesTest,
    ::testing::Values(MergeBinaryTreesTestCase{"SingleNodeMergedWithLargerTree",
                                               {{{"7", "", "", 7}}, "7"},
                                               {{{"2", "3", "6", 2},
                                                 {"3", "", "4", 3},
                                                 {"6", "", "7", 6},
                                                 {"4", "", "", 4},
                                                 {"7", "", "", 7}},
                                                "2"},
                                               {{{"9", "3", "6", 9},
                                                 {"3", "", "4", 3},
                                                 {"6", "", "7", 6},
                                                 {"4", "", "", 4},
                                                 {"7", "", "", 7}},
                                                "9"}},
                      MergeBinaryTreesTestCase{"PartiallyOverlappingTrees",
                                               {{{"1", "3", "2", 1},
                                                 {"3", "5", "", 3},
                                                 {"5", "", "", 5},
                                                 {"2", "", "", 2}},
                                                "1"},
                                               {{{"2", "3", "6", 2},
                                                 {"3", "", "4", 3},
                                                 {"6", "", "7", 6},
                                                 {"4", "", "", 4},
                                                 {"7", "", "", 7}},
                                                "2"},
                                               {{{"3", "6", "8", 3},
                                                 {"6", "5", "4", 6},
                                                 {"5", "", "", 5},
                                                 {"4", "", "", 4},
                                                 {"8", "", "7", 8},
                                                 {"7", "", "", 7}},
                                                "3"}},
                      MergeBinaryTreesTestCase{
                          "OverlappingTreesWithDifferentBranches",
                          {{{"1", "3", "2", 1},
                            {"3", "7", "4", 3},
                            {"7", "", "", 7},
                            {"4", "", "", 4},
                            {"2", "", "", 2}},
                           "1"},
                          {{{"1", "5", "9", 1},
                            {"5", "2", "", 5},
                            {"2", "", "", 2},
                            {"9", "7", "6", 9},
                            {"7", "", "", 7},
                            {"6", "", "", 6}},
                           "1"},
                          {{{"2", "8", "11", 2},
                            {"8", "9", "4", 8},
                            {"9", "", "", 9},
                            {"4", "", "", 4},
                            {"11", "7", "6", 11},
                            {"7", "", "", 7},
                            {"6", "", "", 6}},
                           "2"}}),
    [](const ::testing::TestParamInfo<EncodeTestCase>& info) {
      return info.param.name;
    });

// TEST_F(EncoderTest, EncodeQuoteTest) {
//   constexpr std::array<std::byte, 48> expected = {
//       // Frame header: body size, message type, protocol version.
//       std::byte{0x2C},
//       std::byte{0x00},
//       std::byte{0x01},
//       std::byte{0x01},
//       // Symbol: "AAPL", padded to 12 bytes.
//       std::byte{0x41},
//       std::byte{0x41},
//       std::byte{0x50},
//       std::byte{0x4C},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//
//       // Timestamp: 1234.
//       std::byte{0xD2},
//       std::byte{0x04},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//
//       // Bid quantity: 10.
//       std::byte{0x0A},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//
//       // Bid price: 200.
//       std::byte{0xC8},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//
//       // Ask quantity: 300.
//       std::byte{0x2C},
//       std::byte{0x01},
//       std::byte{0x00},
//       std::byte{0x00},
//
//       // Ask price: 205.
//       std::byte{0xCD},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//       std::byte{0x00},
//   };
//
//   std::array<std::byte, expected.size()> out{};
//   const Quote quote = {{'A', 'A', 'P', 'L'}, 1234, 10, 200, 300, 205};
//   const std::expected<size_t, EncodeError> result = EncodeQuote(quote, out);
//
//   ASSERT_TRUE(result.has_value());
//   EXPECT_EQ(*result, expected.size());
//   EXPECT_EQ(out, expected);
// }

}  // namespace slipstream::test
