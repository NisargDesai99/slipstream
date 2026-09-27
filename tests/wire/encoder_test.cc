#include <gtest/gtest.h>
#include <slipstream/wire/encoder.h>
#include <slipstream/wire/market_data.h>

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

class EncoderTest : public ::testing::Test {
 protected:
  struct EncodeTestCase {
    std::string name;
    MarketDataMessage market_data_message;
    std::span<std::byte> expected;
  };

  struct DecodeTestCase {
    std::string name;
    std::span<std::byte> expected;
    MarketDataMessage expected_market_data_message;
    shared::FrameHeader expected_frame_header;
  };

  void SetUp() override {}
};

TEST_F(EncoderTest, EncodeQuoteTest) {
  constexpr std::array<std::byte, 48> expected = {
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
  };

  std::array<std::byte, expected.size()> out{};
  const Quote quote = {{'A', 'A', 'P', 'L'}, 1234, 10, 200, 300, 205};
  const std::expected<size_t, EncodeError> result = EncodeQuote(quote, out);

  ASSERT_TRUE(result.has_value());
  EXPECT_EQ(*result, expected.size());
  EXPECT_EQ(out, expected);
}

}  // namespace slipstream::test
