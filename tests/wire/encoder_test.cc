#include <../../include/slipstream/market_data.h>
#include <gtest/gtest.h>
#include <slipstream/wire/encoder.h>

#include <cstddef>
#include <expected>
#include <string>
#include <vector>

namespace slipstream::test {
using encoder::Encode;
using encoder::EncodeError;
using market_data::MarketDataMessage;
using market_data::Quote;
using market_data::Trade;

struct EncodeTestCase {
  std::string name;
  MarketDataMessage market_data_message;
  std::vector<std::byte> expected;
};

class EncoderTest : public ::testing::TestWithParam<EncodeTestCase> {};

TEST_P(EncoderTest, ProducesExpectedBytes) {
  const EncodeTestCase& test_case = GetParam();
  std::vector<std::byte> out(test_case.expected.size());

  const std::expected<std::size_t, EncodeError> result =
      Encode(test_case.market_data_message, out);

  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(*result, test_case.expected.size());
  EXPECT_EQ(out, test_case.expected);
}

INSTANTIATE_TEST_SUITE_P(
    GoldenBytes, EncoderTest,
    ::testing::Values(
        EncodeTestCase{
            .name = "Quote",
            .market_data_message = Quote{.symbol = {'A', 'A', 'P', 'L'},
                                         .ts_ns = 1234,
                                         .bid_qty = 10,
                                         .bid_px = 200,
                                         .ask_qty = 300,
                                         .ask_px = 205},
            .expected =
                {
                    // Frame header: body size, message type, protocol version.
                    std::byte{0x2C},
                    std::byte{0x00},
                    std::byte{0x01},
                    std::byte{0x01},

                    // Symbol: "AAPL", padded to 12 bytes.
                    std::byte{0x41},
                    std::byte{0x41},
                    std::byte{0x50},
                    std::byte{0x4C},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},

                    // Timestamp: 1234.
                    std::byte{0xD2},
                    std::byte{0x04},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},

                    // Bid quantity: 10.
                    std::byte{0x0A},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},

                    // Bid price: 200.
                    std::byte{0xC8},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},

                    // Ask quantity: 300.
                    std::byte{0x2C},
                    std::byte{0x01},
                    std::byte{0x00},
                    std::byte{0x00},

                    // Ask price: 205.
                    std::byte{0xCD},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                },
        },
        EncodeTestCase{
            .name = "Trade",
            .market_data_message = Trade{.symbol = {'G', 'O', 'O', 'G'},
                                         .ts_ns = 5431,
                                         .qty = 10,
                                         .px = 100,
                                         .aggressor = 'A',
                                         .id = 19832},
            .expected =
                {
                    // Frame header: body size, message type, protocol version.
                    std::byte{0x29},
                    std::byte{0x00},
                    std::byte{0x02},
                    std::byte{0x01},

                    // Symbol: "GOOG", padded to 12 bytes.
                    std::byte{0x47},
                    std::byte{0x4F},
                    std::byte{0x4F},
                    std::byte{0x47},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},

                    // Timestamp: 5431.
                    std::byte{0x37},
                    std::byte{0x15},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},

                    // Quantity: 10.
                    std::byte{0x0A},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},

                    // Price: 100.
                    std::byte{0x64},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},

                    // Aggressor: 'A'.
                    std::byte{0x41},

                    // ID: 19832.
                    std::byte{0x78},
                    std::byte{0x4D},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                    std::byte{0x00},
                },
        }),
    [](const ::testing::TestParamInfo<EncodeTestCase>& info) {
      return info.param.name;
    });

}  // namespace slipstream::test
