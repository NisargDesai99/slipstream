#include <gtest/gtest.h>
#include <slipstream/analytics/matching_engine.h>

#include <stdexcept>

namespace {
using namespace slipstream;

constexpr Price P(int dollars) {
  return static_cast<Price>(dollars) * kPriceScale;
}

constexpr Symbol kSymbol{'S', 'Y', 'N', 'T', 'H', '1'};

market_data::Quote Q(TimestampNs timestamp, int bid_price,
                     Quantity bid_quantity, int ask_price,
                     Quantity ask_quantity) {
  return market_data::Quote{
      .symbol = kSymbol,
      .ts_ns = timestamp,
      .bid_qty = bid_quantity,
      .bid_px = P(bid_price),
      .ask_qty = ask_quantity,
      .ask_px = P(ask_price),
  };
}

TEST(MatchingEngine, ReplacesQuantityAndKeepsOtherLevels) {
  MatchingEngine engine;
  EXPECT_TRUE(engine.OnQuote(Q(1, 99, 80, 103, 60)).empty());
  EXPECT_TRUE(engine.OnQuote(Q(2, 100, 50, 104, 70)).empty());
  EXPECT_TRUE(engine.OnQuote(Q(3, 100, 20, 104, 25)).empty());

  ASSERT_EQ(engine.book().bids().size(), 2u);
  ASSERT_EQ(engine.book().asks().size(), 2u);
  EXPECT_EQ(engine.book().bids().begin()->first, P(100));
  EXPECT_EQ(engine.book().asks().begin()->first, P(103));
  EXPECT_EQ(engine.book().bids().at(P(99)).remaining, 80u);
  EXPECT_EQ(engine.book().bids().at(P(100)).remaining, 20u);
  EXPECT_EQ(engine.book().asks().at(P(103)).remaining, 60u);
  EXPECT_EQ(engine.book().asks().at(P(104)).remaining, 25u);
}

TEST(MatchingEngine, ZeroQuantityRemovesOnlySpecifiedLevels) {
  MatchingEngine engine;
  engine.OnQuote(Q(1, 99, 80, 103, 60));
  engine.OnQuote(Q(2, 100, 50, 104, 70));
  EXPECT_TRUE(engine.OnQuote(Q(3, 100, 0, 104, 0)).empty());

  EXPECT_FALSE(engine.book().bids().contains(P(100)));
  EXPECT_FALSE(engine.book().asks().contains(P(104)));
  EXPECT_EQ(engine.book().bids().at(P(99)).remaining, 80u);
  EXPECT_EQ(engine.book().asks().at(P(103)).remaining, 60u);
  // Deleting absent levels is harmless and creates no zero-sized levels.
  EXPECT_TRUE(engine.OnQuote(Q(4, 100, 0, 104, 0)).empty());
  EXPECT_EQ(engine.book().bids().size(), 1u);
  EXPECT_EQ(engine.book().asks().size(), 1u);
}

TEST(MatchingEngine, IncomingBidFillsAtRestingAskPrice) {
  MatchingEngine engine;
  engine.OnQuote(Q(1, 99, 10, 101, 40));
  const auto trades = engine.OnQuote(Q(2, 102, 25, 105, 60));

  ASSERT_EQ(trades.size(), 1u);
  EXPECT_EQ(trades[0].symbol, kSymbol);
  EXPECT_EQ(trades[0].ts_ns, 2u);
  EXPECT_EQ(trades[0].px, P(101));
  EXPECT_EQ(trades[0].qty, 25u);
  EXPECT_FALSE(engine.book().bids().contains(P(102)));
  EXPECT_EQ(engine.book().asks().at(P(101)).remaining, 15u);
  EXPECT_EQ(engine.book().asks().at(P(105)).remaining, 60u);
}

TEST(MatchingEngine, IncomingAskFillsAtRestingBidPrice) {
  MatchingEngine engine;
  engine.OnQuote(Q(1, 102, 40, 105, 60));
  const auto trades = engine.OnQuote(Q(2, 99, 10, 101, 25));

  ASSERT_EQ(trades.size(), 1u);
  EXPECT_EQ(trades[0].px, P(102));
  EXPECT_EQ(trades[0].qty, 25u);
  EXPECT_EQ(engine.book().bids().at(P(102)).remaining, 15u);
  EXPECT_FALSE(engine.book().asks().contains(P(101)));
}

TEST(MatchingEngine, SweepsAsksInAscendingPriceOrder) {
  MatchingEngine engine;
  engine.OnQuote(Q(1, 99, 10, 101, 40));
  engine.OnQuote(Q(2, 99, 10, 102, 30));
  const auto trades = engine.OnQuote(Q(3, 103, 80, 105, 60));

  ASSERT_EQ(trades.size(), 2u);
  EXPECT_EQ(trades[0].px, P(101));
  EXPECT_EQ(trades[0].qty, 40u);
  EXPECT_EQ(trades[1].px, P(102));
  EXPECT_EQ(trades[1].qty, 30u);
  EXPECT_EQ(engine.book().bids().at(P(103)).remaining, 10u);
  ASSERT_EQ(engine.book().asks().size(), 1u);
  EXPECT_EQ(engine.book().asks().begin()->first, P(105));
}

TEST(MatchingEngine, SweepsBidsInDescendingPriceOrder) {
  MatchingEngine engine;
  engine.OnQuote(Q(1, 103, 40, 105, 60));
  engine.OnQuote(Q(2, 102, 30, 105, 60));
  const auto trades = engine.OnQuote(Q(3, 99, 10, 101, 80));

  ASSERT_EQ(trades.size(), 2u);
  EXPECT_EQ(trades[0].px, P(103));
  EXPECT_EQ(trades[0].qty, 40u);
  EXPECT_EQ(trades[1].px, P(102));
  EXPECT_EQ(trades[1].qty, 30u);
  EXPECT_EQ(engine.book().asks().at(P(101)).remaining, 10u);
  ASSERT_EQ(engine.book().bids().size(), 1u);
  EXPECT_EQ(engine.book().bids().begin()->first, P(99));
}

TEST(MatchingEngine, ReplacementUsesRemainingQuantity) {
  MatchingEngine engine;
  engine.OnQuote(Q(1, 99, 10, 101, 40));
  engine.OnQuote(Q(2, 102, 25, 105, 60));
  ASSERT_EQ(engine.book().asks().at(P(101)).remaining, 15u);

  EXPECT_TRUE(engine.OnQuote(Q(3, 99, 10, 101, 20)).empty());
  EXPECT_EQ(engine.book().asks().at(P(101)).remaining, 20u);
  const auto trades = engine.OnQuote(Q(4, 102, 25, 105, 60));
  ASSERT_EQ(trades.size(), 1u);
  EXPECT_EQ(trades[0].qty, 20u);
  EXPECT_EQ(engine.book().bids().at(P(102)).remaining, 5u);
}

TEST(MatchingEngine, AppliesBothReplacementsBeforeMatching) {
  MatchingEngine engine;
  engine.OnQuote(Q(1, 99, 10, 101, 40));
  // The new bid crosses the old ask, but the same quote deletes that ask.
  const auto trades = engine.OnQuote(Q(2, 102, 25, 101, 0));

  EXPECT_TRUE(trades.empty());
  EXPECT_TRUE(engine.book().asks().empty());
  EXPECT_EQ(engine.book().bids().at(P(102)).remaining, 25u);
}

TEST(MatchingEngine, EqualPricesMatchAndExhaustBothLevels) {
  MatchingEngine engine;
  engine.OnQuote(Q(1, 99, 10, 101, 25));
  const auto trades = engine.OnQuote(Q(2, 101, 25, 105, 60));

  ASSERT_EQ(trades.size(), 1u);
  EXPECT_EQ(trades[0].px, P(101));
  EXPECT_EQ(trades[0].qty, 25u);
  EXPECT_FALSE(engine.book().bids().contains(P(101)));
  EXPECT_FALSE(engine.book().asks().contains(P(101)));
}

TEST(MatchingEngine, SameQuoteCrossUsesBidFirstConvention) {
  MatchingEngine engine;
  const auto trades = engine.OnQuote(Q(1, 102, 25, 101, 25));

  ASSERT_EQ(trades.size(), 1u);
  EXPECT_EQ(trades[0].px, P(102));
  EXPECT_EQ(trades[0].qty, 25u);
  EXPECT_TRUE(engine.book().bids().empty());
  EXPECT_TRUE(engine.book().asks().empty());
}

TEST(MatchingEngine, UnchangedQuantityReplacementResetsPriority) {
  MatchingEngine engine;
  engine.OnQuote(Q(1, 102, 40, 105, 60));
  // Replacing the ask makes it newer than this quote's bid, even though
  // its price and quantity have not changed.
  const auto trades = engine.OnQuote(Q(2, 106, 25, 105, 60));

  ASSERT_EQ(trades.size(), 1u);
  EXPECT_EQ(trades[0].px, P(106));
  EXPECT_EQ(trades[0].qty, 25u);
}

TEST(MatchingEngine, EqualTimestampsUseCallOrderForPriority) {
  MatchingEngine engine;
  engine.OnQuote(Q(1, 99, 10, 101, 40));
  const auto trades = engine.OnQuote(Q(1, 102, 25, 105, 60));

  ASSERT_EQ(trades.size(), 1u);
  EXPECT_EQ(trades[0].px, P(101));
  EXPECT_EQ(trades[0].ts_ns, 1u);
}

TEST(MatchingEngine, RejectedQuotesDoNotChangeBookOrTimestamp) {
  MatchingEngine engine;
  engine.OnQuote(Q(10, 99, 10, 101, 40));
  auto wrong_symbol = Q(100, 100, 20, 102, 30);
  wrong_symbol.symbol[5] = '2';

  EXPECT_THROW(engine.OnQuote(wrong_symbol), std::invalid_argument);
  EXPECT_THROW(engine.OnQuote(Q(9, 100, 20, 102, 30)), std::invalid_argument);
  EXPECT_EQ(engine.book().bids().at(P(99)).remaining, 10u);
  EXPECT_EQ(engine.book().asks().at(P(101)).remaining, 40u);
  EXPECT_EQ(engine.book().bids().size(), 1u);
  EXPECT_EQ(engine.book().asks().size(), 1u);
  // The rejected future timestamp must not prevent this valid event.
  EXPECT_TRUE(engine.OnQuote(Q(11, 99, 10, 105, 60)).empty());
}

}  // namespace
