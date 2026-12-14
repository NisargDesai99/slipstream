#include <gtest/gtest.h>
#include <session/input_merger.h>
#include <slipstream/execution_engine.h>

#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace slipstream;
constexpr Symbol symbol{'S', 'Y', 'N', 'T', 'H', '1'};

market_data::Quote Q(TimestampNs t, Price bid, Quantity bq, Price ask,
                     Quantity aq) {
  return {symbol, t, bq, bid, aq, ask};
}

market_data::Trade T(
    TimestampNs t, Price px, Quantity qty, std::int64_t id = 1,
    market_data::Aggressor side = market_data::Aggressor::Buy) {
  return {symbol, t, qty, px, side, id};
}

ExecutionConfig Config(std::string_view cap = "1",
                       std::string_view band = "0") {
  return {symbol, 0, 100, 100, ExecutionThresholds::Parse(cap, band).value()};
}

void Warm(ExecutionEngine& engine) {
  for (TimestampNs t = 1; t < 10; ++t) {
    engine.Process(Q(t, 90, 0, 100, 100));
  }
  // External trade at 100 provides benchmark and cumulative market volume.
  engine.Process(Q(100, 100, 100, 110, 100));
  engine.Process(Q(101, 90, 100, 99, 20));
}

const order_entry::NewOrder& Decision(const ExecutionEvents& events) {
  return std::get<order_entry::NewOrder>(events.replies.at(0));
}

long double ReportMetric(const ExecutionEngine& engine,
                         std::string_view label) {
  std::ostringstream report;
  engine.Report(report);
  const auto text = report.str();
  const auto position = text.find(label);
  if (position == std::string::npos) {
    throw std::runtime_error("Missing report metric");
  }
  std::istringstream value{text.substr(position + label.size())};
  long double result = 0;
  if (!(value >> result)) {
    throw std::runtime_error("Report metric is not numeric");
  }
  return result;
}

TEST(ExecutionThresholds, ParsesAndDisplaysExactDecimalUnits) {
  const auto thresholds = ExecutionThresholds::Parse("0.150000001", "5.500001");
  ASSERT_TRUE(thresholds);
  EXPECT_EQ(thresholds->participation_ppb(), 150'000'001u);
  EXPECT_EQ(thresholds->band_micro_bps(), 5'500'001u);
  EXPECT_EQ(thresholds->ParticipationText(), "0.150000001");
  EXPECT_EQ(thresholds->BandBpsText(), "5.500001");

  const auto padded = ExecutionThresholds::Parse(".1500000000", "25.5000000");
  ASSERT_TRUE(padded);
  EXPECT_EQ(padded->ParticipationText(), "0.15");
  EXPECT_EQ(padded->BandBpsText(), "25.5");
  EXPECT_TRUE(ExecutionThresholds::Parse("0", "0"));
  EXPECT_TRUE(ExecutionThresholds::Parse("1", "18446744063709.551615"));
}

TEST(ExecutionThresholds, RejectsInvalidOrUnrepresentableInputs) {
  for (const auto* text : {"", ".", "-1", "1.2.3", "NaN", "1e-3", "0.15a"}) {
    EXPECT_FALSE(ExecutionThresholds::Parse(text, "5")) << text;
    EXPECT_FALSE(ExecutionThresholds::Parse("1", text)) << text;
  }
  EXPECT_FALSE(ExecutionThresholds::Parse("1.000000001", "5"));
  EXPECT_FALSE(ExecutionThresholds::Parse("0.0000000001", "5"));
  EXPECT_FALSE(ExecutionThresholds::Parse("1", "5.0000001"));
  EXPECT_FALSE(ExecutionThresholds::Parse("1", "18446744063709.551616"));
  EXPECT_FALSE(ExecutionThresholds::Parse("1", "9999999999999999999999"));
}

TEST(Vwap, SnapshotPreservesRepeatingFractionAfterExpiration) {
  analytics::Vwap vwap{100};
  EXPECT_FALSE(vwap.snapshot());
  vwap.Add(1, 100, 2);
  vwap.Add(2, 101, 1);
  const auto saved = vwap.snapshot();
  vwap.Advance(103);
  EXPECT_FALSE(vwap.snapshot());
  ASSERT_TRUE(saved);
  EXPECT_EQ(saved->notional, 301);
  EXPECT_EQ(saved->quantity, 3u);
}

TEST(Vwap, WeightedWindowIncludesBoundaryAndExpiresDuringSilence) {
  analytics::Vwap v{100};
  EXPECT_FALSE(v.value());
  v.Add(10, 100, 10);
  v.Add(20, 200, 30);
  EXPECT_EQ(*v.value(), 175);
  v.Advance(110);
  EXPECT_EQ(v.quantity(), 40u);
  v.Advance(111);
  EXPECT_EQ(*v.value(), 200);
  v.Advance(121);
  EXPECT_FALSE(v.value());
  EXPECT_EQ(v.notional(), 0);
}

TEST(Vwap, UsesWideNotionalAndRejectsTimeReversal) {
  analytics::Vwap v{100};
  const Price price = std::numeric_limits<Price>::max();
  const Quantity qty = std::numeric_limits<Quantity>::max();
  v.Add(1, price, qty);
  v.Add(1, price, qty);
  // (2^63 - 1) * (2^32 - 1) * 2, expressed as independently known words.
  EXPECT_EQ(v.notional(),
            Int128::FromWords(0xFFFF'FFFE, 0xFFFF'FFFE'0000'0002ULL));
  EXPECT_EQ(v.quantity(), static_cast<std::uint64_t>(qty) * 2);
  EXPECT_THROW(v.Advance(0), std::invalid_argument);
}

TEST(InputMerger, WaitsForDelayedEarlierStream) {
  session::InputMerger merge;
  merge.Push(0, market_data::MarketDataMessage{Q(20, 90, 10, 100, 10)});
  EXPECT_FALSE(merge.Next());
  merge.Push(1, market_data::MarketDataMessage{T(10, 100, 1)});
  ASSERT_TRUE(std::holds_alternative<market_data::Trade>(*merge.Next()));
  EXPECT_FALSE(merge.Next());
  merge.Push(1, synchronization::Progress{30});
  ASSERT_TRUE(std::holds_alternative<market_data::Quote>(*merge.Next()));
}

TEST(InputMerger, AllQuotesAtEqualTimestampPrecedeIntents) {
  session::InputMerger merge;
  merge.Push(1, market_data::MarketDataMessage{T(10, 100, 1)});
  merge.Push(0, synchronization::Progress{10});
  EXPECT_FALSE(merge.Next());
  for (int i = 0; i < 2; ++i) {
    merge.Push(0, market_data::MarketDataMessage{Q(10, 90, 10, 100, 10)});
    ASSERT_TRUE(std::holds_alternative<market_data::Quote>(*merge.Next()));
  }
  EXPECT_FALSE(merge.Next());
  merge.Push(0, synchronization::Progress{11});
  ASSERT_TRUE(std::holds_alternative<market_data::Trade>(*merge.Next()));
}

TEST(InputMerger, CompletionReleasesOtherHeadAndRejectsFalseProgress) {
  session::InputMerger merge;
  merge.Push(0, synchronization::Progress{10});
  EXPECT_THROW(merge.Push(0, synchronization::Progress{9}),
               std::invalid_argument);
  EXPECT_THROW(
      merge.Push(0, market_data::MarketDataMessage{Q(9, 90, 10, 100, 10)}),
      std::invalid_argument);
  merge.Push(1, market_data::MarketDataMessage{T(20, 100, 1)});
  merge.Finish(0);
  EXPECT_TRUE(merge.Next());
  merge.Finish(1);
  EXPECT_TRUE(merge.Done());
}

TEST(OwnOrders, QuoteReplacementPreservesRestingOrderAndCumulativeFills) {
  MatchingEngine engine;
  std::vector<OwnFill> fills;
  MatchHooks hooks{{}, [&](const MatchEvent& event) {
                     if (const auto* fill = std::get_if<OwnFill>(&event)) {
                       fills.push_back(*fill);
                     }
                   }};
  engine.ApplyQuote(Q(1, 90, 10, 105, 20), hooks);
  engine.Submit({1, T(2, 100, 30)}, 2, hooks);
  engine.ApplyQuote(Q(3, 100, 0, 99, 10), hooks);
  ASSERT_EQ(fills.size(), 1u);
  EXPECT_EQ(fills[0].px, 100);
  EXPECT_EQ(fills[0].cumulative_qty, 10u);
  EXPECT_FALSE(fills[0].complete);
  engine.ApplyQuote(Q(4, 100, 0, 98, 20), hooks);
  ASSERT_EQ(fills.size(), 2u);
  EXPECT_EQ(fills[1].cumulative_qty, 30u);
  EXPECT_EQ(fills[1].average_px, 100);
  EXPECT_TRUE(fills[1].complete);
}

TEST(OwnOrders, PriceTimePriorityAndNoSelfMatching) {
  MatchingEngine engine;
  std::vector<OwnFill> fills;
  MatchHooks hooks{{}, [&](const MatchEvent& event) {
                     if (const auto* fill = std::get_if<OwnFill>(&event)) {
                       fills.push_back(*fill);
                     }
                   }};
  engine.Submit({1, T(1, 100, 10)}, 1, hooks);
  engine.Submit({2, T(2, 100, 10, 2)}, 2, hooks);
  engine.Submit({3, T(3, 99, 10, 3, market_data::Aggressor::Sell)}, 3, hooks);
  EXPECT_TRUE(fills.empty());
  engine.ApplyQuote(Q(4, 90, 0, 100, 15), hooks);
  ASSERT_EQ(fills.size(), 2u);
  EXPECT_EQ(fills[0].order_id, 1u);
  EXPECT_EQ(fills[1].order_id, 2u);
  EXPECT_EQ(fills[1].qty, 5u);
  EXPECT_EQ(engine.orders().at(3).remaining, 10u);
}

TEST(Execution, WarmupDefersUntilTimeAndQuoteCountAreSatisfied) {
  ExecutionEngine engine{Config()};
  EXPECT_TRUE(engine.Process(T(0, 100, 5)).replies.empty());
  for (TimestampNs t = 1; t < 10; ++t) {
    EXPECT_TRUE(engine.Process(Q(t, 90, 0, 100, 100)).replies.empty());
  }
  EXPECT_TRUE(engine.Process(market_data::Heartbeat{100}).replies.empty());
  const auto events = engine.Process(Q(100, 100, 100, 110, 100));
  ASSERT_FALSE(events.replies.empty());
  EXPECT_EQ(Decision(events).status, order_entry::Status::Rejected);
  // VWAP was missing at arrival, even though it exists when assessed.
  EXPECT_EQ(std::get<order_entry::ExecReport>(events.replies[1]).reason_code,
            5);
  EXPECT_EQ(engine.deferred_count(), 0u);
}

TEST(Execution, PartialFillsEnterVwapOnceAtTheirExecutionTimes) {
  ExecutionEngine engine{Config()};
  Warm(engine);
  const auto first = engine.Process(T(102, 99, 30));
  EXPECT_EQ(Decision(first).status, order_entry::Status::Accepted);
  ASSERT_EQ(first.fills.size(), 1u);
  EXPECT_EQ(first.fills[0].qty, 20u);
  EXPECT_EQ(first.fills[0].px, 99);
  EXPECT_EQ(first.fills[0].ts_ns, 102u);
  EXPECT_TRUE(first.market_trades.empty());
  EXPECT_EQ(engine.reserved_quantity(), 10u);
  EXPECT_EQ(engine.vwap().quantity(), 120u);
  EXPECT_EQ(engine.vwap().notional(), 11980);
  EXPECT_EQ(*engine.vwap().value(), 11980.0L / 120);
  const auto last = engine.Process(Q(103, 90, 100, 98, 20));
  ASSERT_EQ(last.fills.size(), 1u);
  EXPECT_TRUE(last.fills[0].complete);
  EXPECT_EQ(last.fills[0].qty, 10u);
  EXPECT_EQ(last.fills[0].cumulative_qty, 30u);
  EXPECT_EQ(last.fills[0].px,
            99);  // Resting order's price, not the quote's 98.
  EXPECT_EQ(last.fills[0].ts_ns, 103u);
  EXPECT_EQ(last.fills[0].average_px, 99);
  EXPECT_TRUE(last.market_trades.empty());
  EXPECT_EQ(engine.executed_quantity(), 30u);
  EXPECT_EQ(engine.market_quantity(), 100u);
  EXPECT_EQ(engine.reserved_quantity(), 0u);
  EXPECT_EQ(engine.vwap().quantity(), 130u);
  EXPECT_EQ(engine.vwap().notional(), 12970);
  EXPECT_EQ(*engine.vwap().value(), 12970.0L / 130);
  EXPECT_NEAR(ReportMetric(engine, "session VWAP"),
              12970.0L / 130 / kPriceScale, 1e-8L);
  EXPECT_NEAR(ReportMetric(engine, "rolling VWAP"),
              12970.0L / 130 / kPriceScale, 1e-8L);

  // External volume expires first; fills expire by execution time, not by
  // the original intent's timestamp. The window includes its lower boundary.
  engine.Process(market_data::Heartbeat{201});
  EXPECT_EQ(engine.vwap().quantity(), 30u);
  EXPECT_EQ(*engine.vwap().value(), 99);
  engine.Process(market_data::Heartbeat{202});
  EXPECT_EQ(engine.vwap().quantity(), 30u);
  engine.Process(market_data::Heartbeat{203});
  EXPECT_EQ(engine.vwap().quantity(), 10u);
  EXPECT_EQ(engine.vwap().notional(), 990);
  engine.Process(market_data::Heartbeat{204});
  EXPECT_FALSE(engine.vwap().value());
  EXPECT_EQ(engine.vwap().quantity(), 0u);
  EXPECT_EQ(engine.vwap().notional(), 0);
  EXPECT_NEAR(ReportMetric(engine, "session VWAP"),
              12970.0L / 130 / kPriceScale, 1e-8L);
}

TEST(Execution, FractionalBandUsesExactRepeatingArrivalVwap) {
  ExecutionEngine engine{Config("1", "5.5")};
  // 2 x 6667 + 1 x 6666 gives VWAP 20000/3. The exact buy cutoff
  // is 6663 ticks. Rounding VWAP to 6666 ticks would reject this ask.
  engine.Process(Q(1, 0, 0, 6667, 2));
  engine.Process(Q(2, 6667, 2, 7000, 0));
  engine.Process(Q(3, 0, 0, 6666, 1));
  engine.Process(Q(4, 6666, 1, 7000, 0));
  engine.Process(Q(5, 0, 0, 6663, 1));
  EXPECT_TRUE(engine.Process(T(6, 6500, 1)).replies.empty());

  for (TimestampNs t = 7; t <= 11; ++t) {
    engine.Process(Q(t, 0, 0, 6663, 0));
  }
  const auto ready = engine.Process(market_data::Heartbeat{105});
  EXPECT_FALSE(engine.vwap().snapshot());
  EXPECT_EQ(Decision(ready).status, order_entry::Status::Accepted);
}

TEST(Execution, FractionalBandDistinguishesOneTickBeyond128BitProducts) {
  using market_data::Aggressor;
  using order_entry::Status;
  const auto assess = [](Aggressor side, Price opposing_price) {
    ExecutionEngine engine{Config("1", "5.5")};
    constexpr Price kBenchmark = 8'000'000'000'000'000'000;
    constexpr auto kVolume = std::numeric_limits<Quantity>::max();
    constexpr auto kMaxPrice = std::numeric_limits<Price>::max();
    for (TimestampNs t = 1; t < 10; ++t) {
      engine.Process(Q(t, 0, 0, kBenchmark, kVolume));
    }
    engine.Process(Q(100, kBenchmark, kVolume, kMaxPrice, 0));

    if (side == Aggressor::Buy) {
      engine.Process(Q(101, 0, 0, opposing_price, 1));
      return Decision(engine.Process(T(102, 1, 1))).status;
    }
    engine.Process(Q(101, opposing_price, 1, kMaxPrice, 0));
    return Decision(engine.Process(T(102, kMaxPrice, 1, 1, side))).status;
  };

  constexpr Price kBuyLimit = 7'995'600'000'000'000'000;
  constexpr Price kSellLimit = 8'004'400'000'000'000'000;
  EXPECT_EQ(assess(Aggressor::Buy, kBuyLimit - 1), Status::Accepted);
  EXPECT_EQ(assess(Aggressor::Buy, kBuyLimit), Status::Accepted);
  EXPECT_EQ(assess(Aggressor::Buy, kBuyLimit + 1), Status::Rejected);
  EXPECT_EQ(assess(Aggressor::Sell, kSellLimit - 1), Status::Rejected);
  EXPECT_EQ(assess(Aggressor::Sell, kSellLimit), Status::Accepted);
  EXPECT_EQ(assess(Aggressor::Sell, kSellLimit + 1), Status::Accepted);
}

TEST(Execution, BandAboveOneHundredPercentDoesNotWrapBuyThreshold) {
  ExecutionEngine engine{Config("1", "10000.000001")};
  Warm(engine);
  const auto events = engine.Process(T(102, 98, 1));
  EXPECT_EQ(Decision(events).status, order_entry::Status::Rejected);
  EXPECT_EQ(std::get<order_entry::ExecReport>(events.replies.at(1)).reason_code,
            2);
}

TEST(Execution, AssessmentAtBandBoundaryAndSlippageUsePreFillVwap) {
  ExecutionEngine engine{Config("1", "100")};
  Warm(engine);
  const auto events = engine.Process(T(102, 99, 20));
  EXPECT_EQ(Decision(events).status, order_entry::Status::Accepted);
  ASSERT_EQ(events.fills.size(), 1u);
  EXPECT_EQ(events.fills[0].qty, 20u);
  EXPECT_EQ(*engine.vwap().value(), 11980.0L / 120);
  // (99 - 100) / 100 * 10000, before this fill changes VWAP.
  EXPECT_EQ(ReportMetric(engine, "slippage vs VWAP bps"), -100);
}

TEST(Execution, AdmittedOrderSweepsWithinLimitDespiteVwapChangingBetweenFills) {
  ExecutionEngine engine{Config("1", "100")};
  Warm(engine);
  engine.Process(Q(102, 90, 100, 98, 10));
  const auto events = engine.Process(T(103, 99, 40));
  EXPECT_EQ(Decision(events).status, order_entry::Status::Accepted);
  ASSERT_EQ(events.fills.size(), 2u);
  EXPECT_EQ(events.fills[0].px, 98);
  EXPECT_EQ(events.fills[0].qty, 10u);
  // The first fill lowers VWAP, so ask 99 no longer satisfies the 1% band.
  // Admission already succeeded: the next fill still executes within the limit.
  EXPECT_EQ(events.fills[1].px, 99);
  EXPECT_EQ(events.fills[1].qty, 20u);
  EXPECT_EQ(events.fills[1].cumulative_qty, 30u);
  EXPECT_FALSE(events.fills[1].complete);
  EXPECT_EQ(engine.vwap().quantity(), 130u);
  EXPECT_EQ(engine.vwap().notional(), 12960);
  EXPECT_EQ(*engine.vwap().value(), 12960.0L / 130);
  EXPECT_EQ(engine.executed_quantity(), 30u);
  EXPECT_EQ(engine.reserved_quantity(), 10u);
  EXPECT_EQ(engine.matching().orders().at(1).remaining, 10u);
  // Liquidity above the buy limit remains untouched.
  EXPECT_EQ(engine.matching().book().asks().at(110).remaining, 100u);
  const auto second_benchmark = 10980.0L / 110;
  const auto second_slippage =
      (99 - second_benchmark) / second_benchmark * 10000;
  EXPECT_NEAR(ReportMetric(engine, "slippage vs VWAP bps"),
              (-200 * 10 + second_slippage * 20) / 30, 1e-3L);
}

TEST(Execution, AssessmentLimitsDoNotBlockBookEntryButDuplicatesDo) {
  ExecutionEngine engine{Config("0.5")};
  Warm(engine);
  EXPECT_EQ(Decision(engine.Process(T(102, 98, 40))).status,
            order_entry::Status::Accepted);
  EXPECT_EQ(engine.reserved_quantity(), 40u);
  const auto capped = engine.Process(T(103, 98, 20, 2));
  EXPECT_EQ(Decision(capped).status, order_entry::Status::Rejected);
  EXPECT_EQ(
      std::get<order_entry::ExecReport>(capped.replies.back()).reason_code, 4);
  const auto oversized = engine.Process(T(104, 98, 101, 3));
  EXPECT_EQ(
      std::get<order_entry::ExecReport>(oversized.replies.back()).reason_code,
      3);
  const auto duplicate = engine.Process(T(105, 98, 1));
  EXPECT_EQ(
      std::get<order_entry::ExecReport>(duplicate.replies.back()).reason_code,
      1);
  EXPECT_EQ(std::get<order_entry::ExecReport>(capped.replies[1]).status, 0);
  EXPECT_EQ(std::get<order_entry::ExecReport>(oversized.replies[1]).status, 0);
  EXPECT_EQ(std::get<order_entry::ExecReport>(duplicate.replies[1]).status, 3);
  EXPECT_EQ(engine.matching().orders().size(), 3u);
  EXPECT_EQ(engine.reserved_quantity(), 161u);
  // Unfilled quantity contributes nothing, regardless of assessment status.
  EXPECT_EQ(engine.vwap().quantity(), 100u);
  EXPECT_EQ(engine.vwap().notional(), 10000);
  EXPECT_EQ(engine.executed_quantity(), 0u);
}

TEST(Execution, MissingVwapRejectsAssessmentButBothOrdersRemainExecutable) {
  ExecutionEngine engine{Config("1", "100")};
  Warm(engine);
  auto order = engine.Process(T(102, 98, 10));
  EXPECT_EQ(Decision(order).status, order_entry::Status::Accepted);
  EXPECT_TRUE(order.fills.empty());
  engine.Process(market_data::Heartbeat{201});
  EXPECT_FALSE(engine.vwap().value());
  const auto rejected = engine.Process(T(202, 98, 10, 2));
  EXPECT_EQ(Decision(rejected).status, order_entry::Status::Rejected);
  EXPECT_EQ(
      std::get<order_entry::ExecReport>(rejected.replies.back()).reason_code,
      5);
  EXPECT_EQ(std::get<order_entry::ExecReport>(rejected.replies[1]).status, 0);
  EXPECT_EQ(engine.reserved_quantity(), 20u);

  const auto filled = engine.Process(Q(203, 90, 100, 97, 10));
  ASSERT_EQ(filled.fills.size(), 1u);
  EXPECT_EQ(filled.fills[0].order_id, 1u);
  EXPECT_EQ(filled.fills[0].px, 98);
  EXPECT_TRUE(filled.fills[0].complete);
  EXPECT_EQ(engine.executed_quantity(), 10u);
  EXPECT_EQ(engine.reserved_quantity(), 10u);
  EXPECT_EQ(engine.vwap().quantity(), 10u);
  EXPECT_EQ(engine.vwap().notional(), 980);
  std::ostringstream report;
  engine.Report(report);
  EXPECT_NE(report.str().find("slippage vs VWAP bps N/A"), std::string::npos);

  // The first fill restores VWAP. A later fill has measurable slippage, whose
  // average must exclude the earlier quantity with no pre-fill benchmark.
  const auto next = engine.Process(Q(204, 90, 100, 97, 10));
  ASSERT_EQ(next.fills.size(), 1u);
  EXPECT_EQ(next.fills[0].order_id, 2u);
  EXPECT_EQ(next.fills[0].px, 98);
  EXPECT_EQ(engine.executed_quantity(), 20u);
  EXPECT_EQ(engine.reserved_quantity(), 0u);
  engine.Process(Q(205, 90, 100, 97, 10));
  const auto last = engine.Process(T(206, 97, 10, 3));
  ASSERT_EQ(last.fills.size(), 1u);
  // Only the measured 10 at 98 and 10 at 97 enter the slippage average.
  EXPECT_NEAR(ReportMetric(engine, "slippage vs VWAP bps"),
              ((97.0L - 98) / 98 * 10000) / 2, 1e-3L);
}

TEST(Execution, PartiallyFilledOrderKeepsEligibilityOnLaterQuote) {
  ExecutionEngine engine{Config("1", "100")};
  Warm(engine);
  const auto first = engine.Process(T(102, 99, 30));
  EXPECT_EQ(Decision(first).status, order_entry::Status::Accepted);
  ASSERT_EQ(first.fills.size(), 1u);
  EXPECT_EQ(first.fills[0].qty, 20u);
  ASSERT_TRUE(engine.vwap().value());
  EXPECT_LT(*engine.vwap().value() * 0.99L, 99);

  const auto last = engine.Process(Q(103, 90, 100, 99, 10));
  ASSERT_EQ(last.fills.size(), 1u);
  EXPECT_EQ(last.fills[0].qty, 10u);
  EXPECT_EQ(last.fills[0].px, 99);
  EXPECT_TRUE(last.fills[0].complete);
  EXPECT_EQ(engine.reserved_quantity(), 0u);
}

TEST(Execution, BandRejectedBuyAndSellBothEnterBookAndFill) {
  ExecutionEngine engine{Config("1", "200")};
  Warm(engine);
  const auto buy = engine.Process(T(102, 99, 10));
  EXPECT_EQ(Decision(buy).status, order_entry::Status::Rejected);
  EXPECT_EQ(std::get<order_entry::ExecReport>(buy.replies[1]).reason_code, 2);
  EXPECT_EQ(std::get<order_entry::ExecReport>(buy.replies[1]).status, 0);
  ASSERT_EQ(buy.fills.size(), 1u);
  EXPECT_EQ(buy.fills[0].qty, 10u);
  engine.Process(Q(103, 101, 10, 99, 0));
  const auto sell =
      engine.Process(T(104, 101, 10, 2, market_data::Aggressor::Sell));
  EXPECT_EQ(Decision(sell).status, order_entry::Status::Rejected);
  EXPECT_EQ(std::get<order_entry::ExecReport>(sell.replies[1]).reason_code, 2);
  ASSERT_EQ(sell.fills.size(), 1u);
  EXPECT_EQ(sell.fills[0].qty, 10u);
  EXPECT_EQ(engine.matching().orders().size(), 2u);
  EXPECT_EQ(engine.executed_quantity(), 20u);
  EXPECT_EQ(engine.reserved_quantity(), 0u);
}

TEST(Execution, HaltBlocksAdmittedOrderUntilOpenEvenAfterVwapExpires) {
  ExecutionEngine engine{Config("1", "100")};
  Warm(engine);
  EXPECT_EQ(Decision(engine.Process(T(102, 98, 10))).status,
            order_entry::Status::Accepted);
  engine.Process(
      market_data::SessionControl{103, market_data::SessionState::Halt});
  EXPECT_TRUE(engine.Process(Q(201, 90, 100, 97, 10)).fills.empty());
  EXPECT_EQ(engine.reserved_quantity(), 10u);
  EXPECT_FALSE(engine.vwap().value());

  const auto resumed = engine.Process(
      market_data::SessionControl{202, market_data::SessionState::Open});
  ASSERT_EQ(resumed.fills.size(), 1u);
  EXPECT_TRUE(resumed.fills[0].complete);
  EXPECT_EQ(engine.reserved_quantity(), 0u);
}

TEST(Execution, HaltKeepsVwapUpdatingAndOpenResumes) {
  ExecutionEngine engine{Config()};
  Warm(engine);
  engine.Process(
      market_data::SessionControl{102, market_data::SessionState::Halt});
  EXPECT_TRUE(engine.Process(T(103, 100, 10)).replies.empty());
  // Crossing external liquidity still generates volume while halted.
  engine.Process(Q(104, 99, 5, 110, 100));
  EXPECT_EQ(engine.market_quantity(), 105u);
  const auto resumed = engine.Process(
      market_data::SessionControl{105, market_data::SessionState::Open});
  EXPECT_EQ(Decision(resumed).status, order_entry::Status::Accepted);
  EXPECT_EQ(engine.executed_quantity(), 10u);
}

TEST(Execution, SellUsesBidAndInvalidSideIsRejected) {
  ExecutionEngine engine{Config()};
  Warm(engine);
  engine.Process(Q(102, 101, 10, 99, 0));
  const auto sold =
      engine.Process(T(103, 100, 5, 1, market_data::Aggressor::Sell));
  EXPECT_EQ(Decision(sold).status, order_entry::Status::Accepted);
  ASSERT_EQ(sold.fills.size(), 1u);
  EXPECT_EQ(sold.fills[0].px, 101);
  EXPECT_EQ(engine.vwap().quantity(), 105u);
  EXPECT_EQ(engine.vwap().notional(), 10505);
  EXPECT_EQ(*engine.vwap().value(), 10505.0L / 105);
  EXPECT_EQ(engine.market_quantity(), 100u);
  const auto bad =
      engine.Process(T(104, 100, 5, 2, market_data::Aggressor::Unknown));
  EXPECT_EQ(std::get<order_entry::ExecReport>(bad.replies.back()).reason_code,
            1);
  EXPECT_EQ(engine.vwap().quantity(), 105u);
  EXPECT_EQ(engine.vwap().notional(), 10505);
}

TEST(Execution, ParticipationIncludesExactBoundaryAndRemainsCumulative) {
  ExecutionEngine engine{Config("0.15")};
  Warm(engine);
  const auto accepted = engine.Process(T(102, 98, 15));
  EXPECT_EQ(Decision(accepted).status, order_entry::Status::Accepted);
  EXPECT_EQ(engine.reserved_quantity(), 15u);
  EXPECT_EQ(Decision(engine.Process(T(103, 98, 1, 2))).status,
            order_entry::Status::Rejected);
  engine.Process(market_data::Heartbeat{201});
  EXPECT_FALSE(engine.vwap().value());
  EXPECT_EQ(engine.market_quantity(), 100u);
}

TEST(Execution, WarmupFillsBuildVwapAndReportsWaitBehindAssessment) {
  ExecutionEngine engine{Config()};
  engine.Process(Q(1, 90, 0, 100, 5));
  const auto first = engine.Process(T(2, 100, 10));
  ASSERT_EQ(first.fills.size(), 1u);
  EXPECT_EQ(first.fills[0].qty, 5u);
  EXPECT_TRUE(first.replies.empty());
  const auto last = engine.Process(Q(3, 90, 0, 99, 5));
  ASSERT_EQ(last.fills.size(), 1u);
  EXPECT_TRUE(last.fills[0].complete);
  EXPECT_TRUE(last.replies.empty());
  EXPECT_EQ(engine.vwap().quantity(), 10u);
  EXPECT_EQ(engine.vwap().notional(), 1000);
  EXPECT_EQ(engine.executed_quantity(), 10u);
  EXPECT_EQ(engine.deferred_count(), 1u);
  EXPECT_TRUE(engine.Process(market_data::Heartbeat{100}).replies.empty());

  for (TimestampNs t = 101; t < 108; ++t) {
    EXPECT_TRUE(engine.Process(Q(t, 90, 0, 110, 10)).replies.empty());
  }
  const auto ready = engine.Process(Q(108, 90, 0, 110, 10));
  ASSERT_EQ(ready.replies.size(), 4u);
  EXPECT_EQ(Decision(ready).status, order_entry::Status::Rejected);
  EXPECT_EQ(Decision(ready).ts_ns, 108u);
  const auto& ack = std::get<order_entry::ExecReport>(ready.replies[1]);
  EXPECT_EQ(ack.status, 0);
  EXPECT_EQ(ack.reason_code, 5);
  EXPECT_EQ(ack.ts_ns, 2u);
  const auto& partial = std::get<order_entry::ExecReport>(ready.replies[2]);
  EXPECT_EQ(partial.status, 2);
  EXPECT_EQ(partial.ts_ns, 2u);
  EXPECT_EQ(partial.filled_qty, 5u);
  const auto& fill = std::get<order_entry::ExecReport>(ready.replies[3]);
  EXPECT_EQ(fill.status, 1);
  EXPECT_EQ(fill.ts_ns, 3u);
  EXPECT_EQ(fill.filled_qty, 10u);
  EXPECT_EQ(engine.deferred_count(), 0u);
  EXPECT_EQ(engine.executed_quantity(), 10u);
  EXPECT_FALSE(engine.vwap().value());
  EXPECT_TRUE(engine.Process(market_data::Heartbeat{109}).replies.empty());
}

TEST(Execution, DeferredAssessmentUsesArrivalPriceAndVwapDespiteLaterChanges) {
  ExecutionEngine engine{Config("1", "100")};
  engine.Process(Q(1, 90, 0, 100, 100));
  engine.Process(Q(2, 100, 100, 110, 100));
  engine.Process(Q(3, 90, 100, 99, 20));
  EXPECT_TRUE(engine.Process(T(4, 98, 10)).replies.empty());
  engine.Process(Q(5, 90, 100, 99, 0));
  for (TimestampNs t = 6; t <= 11; ++t) {
    EXPECT_TRUE(engine.Process(Q(t, 90, 100, 110, 100)).replies.empty());
  }
  // The initial print expires and current ask is 110. Arrival VWAP 100 and
  // arrival ask 99 still qualify for the recorded 1% improvement assessment.
  const auto ready = engine.Process(market_data::Heartbeat{103});
  ASSERT_EQ(ready.replies.size(), 2u);
  EXPECT_EQ(Decision(ready).status, order_entry::Status::Accepted);
  EXPECT_EQ(std::get<order_entry::ExecReport>(ready.replies[1]).reason_code, 0);
  EXPECT_FALSE(engine.vwap().value());
  EXPECT_EQ(engine.reserved_quantity(), 10u);
}

TEST(Execution, DeferredParticipationUsesArrivalVolumeAndCommitment) {
  ExecutionEngine engine{Config("0.15")};
  engine.Process(Q(1, 90, 0, 100, 100));
  engine.Process(Q(2, 100, 10, 110, 100));
  engine.Process(Q(3, 90, 0, 99, 20));
  EXPECT_TRUE(engine.Process(T(4, 98, 10)).replies.empty());
  // Later market volume would permit 10, but arrival volume was only 10.
  engine.Process(Q(5, 100, 100, 110, 100));
  for (TimestampNs t = 6; t <= 11; ++t) {
    engine.Process(Q(t, 90, 0, 99, 20));
  }
  EXPECT_GE(engine.market_quantity(), 100u);
  const auto ready = engine.Process(market_data::Heartbeat{100});
  ASSERT_EQ(ready.replies.size(), 2u);
  EXPECT_EQ(Decision(ready).status, order_entry::Status::Rejected);
  EXPECT_EQ(std::get<order_entry::ExecReport>(ready.replies[1]).reason_code, 4);
  EXPECT_EQ(engine.reserved_quantity(), 10u);
}

TEST(Execution, QuantityAndParticipationRejectionsStillExecute) {
  ExecutionEngine oversized{Config()};
  Warm(oversized);
  const auto large = oversized.Process(T(102, 99, 101));
  EXPECT_EQ(Decision(large).status, order_entry::Status::Rejected);
  EXPECT_EQ(std::get<order_entry::ExecReport>(large.replies[1]).status, 0);
  EXPECT_EQ(std::get<order_entry::ExecReport>(large.replies[1]).reason_code, 3);
  ASSERT_EQ(large.fills.size(), 1u);
  EXPECT_EQ(large.fills[0].qty, 20u);
  EXPECT_EQ(oversized.reserved_quantity(), 81u);

  ExecutionEngine capped{Config("0.15")};
  Warm(capped);
  const auto exceeded = capped.Process(T(102, 99, 20));
  EXPECT_EQ(Decision(exceeded).status, order_entry::Status::Rejected);
  EXPECT_EQ(std::get<order_entry::ExecReport>(exceeded.replies[1]).reason_code,
            4);
  ASSERT_EQ(exceeded.fills.size(), 1u);
  EXPECT_TRUE(exceeded.fills[0].complete);
  EXPECT_EQ(capped.executed_quantity(), 20u);
  EXPECT_EQ(capped.vwap().quantity(), 120u);
}

TEST(Execution, InvalidAndDuplicateWarmupRowsNeverEnterBook) {
  ExecutionEngine engine{Config()};
  engine.Process(Q(1, 90, 0, 100, 100));
  engine.Process(T(2, 98, 10, 42));
  engine.Process(T(3, 98, 10, 42));
  engine.Process(T(4, 98, 0, 43));
  engine.Process(T(5, 98, 10, 44, market_data::Aggressor::Unknown));
  EXPECT_EQ(engine.matching().orders().size(), 1u);
  EXPECT_EQ(engine.reserved_quantity(), 10u);
  EXPECT_EQ(engine.deferred_count(), 4u);
  for (TimestampNs t = 6; t <= 14; ++t) {
    engine.Process(Q(t, 90, 0, 100, 100));
  }
  const auto ready = engine.Process(market_data::Heartbeat{100});
  ASSERT_EQ(ready.replies.size(), 8u);
  for (std::size_t i = 0; i < 4; ++i) {
    EXPECT_EQ(
        std::get<order_entry::NewOrder>(ready.replies[i * 2]).client_order_id,
        i + 1);
    EXPECT_EQ(
        std::get<order_entry::ExecReport>(ready.replies[i * 2 + 1]).status,
        i == 0 ? 0 : 3);
  }
}

TEST(Execution, CloseBeforeWarmupKeepsAssessmentsPendingWithoutLosingFills) {
  ExecutionEngine engine{Config()};
  engine.Process(Q(1, 90, 0, 100, 10));
  EXPECT_TRUE(engine.Process(T(2, 100, 10)).replies.empty());
  const auto close = engine.Process(
      market_data::SessionControl{3, market_data::SessionState::Close});
  EXPECT_TRUE(close.replies.empty());
  EXPECT_EQ(engine.deferred_count(), 1u);
  EXPECT_EQ(engine.executed_quantity(), 10u);
  EXPECT_EQ(engine.vwap().quantity(), 10u);
  EXPECT_THROW(engine.Process(market_data::Heartbeat{100}), std::runtime_error);
}
}  // namespace
