#include <slipstream/execution_engine.h>

#include <limits>
#include <stdexcept>
#include <utility>

namespace slipstream {

namespace {
void AddQuantity(std::uint64_t& total, std::uint64_t quantity) {
  if (quantity > std::numeric_limits<std::uint64_t>::max() - total) {
    throw std::overflow_error("Session quantity overflow");
  }
  total += quantity;
}

// Compare price * quantity * scale against notional * (scale +/- band).
// Price and quantity fit in a signed 128-bit product, but scaling may not.
bool MeetsBand(const analytics::VwapSnapshot& benchmark, Price price, bool buy,
               std::uint64_t band) {
  constexpr auto kScale = ExecutionThresholds::kMicroBpsPerUnit;
  const auto price_notional = Int128{price} * benchmark.quantity;
  if (!buy) {
    return Int128::CompareProducts(price_notional, kScale, benchmark.notional,
                                   kScale + band) >= 0;
  }

  // A band above 100% yields a negative buy threshold. Keep the unsigned
  // multiplier positive and put the sign on the known-positive notional.
  if (band > kScale) {
    return Int128::CompareProducts(price_notional, kScale, -benchmark.notional,
                                   band - kScale) <= 0;
  }
  return Int128::CompareProducts(price_notional, kScale, benchmark.notional,
                                 kScale - band) <= 0;
}

}  // namespace

ExecutionEngine::ExecutionEngine(ExecutionConfig config)
    : config_(config), vwap_(config.window_ns), now_(config.origin) {
  if (!config.max_quantity) {
    throw std::invalid_argument("Maximum quantity must be positive");
  }
}

bool ExecutionEngine::Warm() const {
  return now_ - config_.origin >= config_.window_ns && quote_count_ >= 10;
}

ExecutionEngine::Assessment ExecutionEngine::CaptureAssessment(
    const OrderIntent& intent) {
  const auto& trade = intent.trade;
  const auto& book = matching_.book();
  std::optional<Price> opposing_price;
  if (trade.aggressor == market_data::Aggressor::Buy && !book.asks().empty()) {
    opposing_price = book.asks().begin()->first;
  } else if (trade.aggressor == market_data::Aggressor::Sell &&
             !book.bids().empty()) {
    opposing_price = book.bids().begin()->first;
  }

  std::uint8_t invalid_reason = 0;
  if (trade.aggressor != market_data::Aggressor::Buy &&
      trade.aggressor != market_data::Aggressor::Sell) {
    invalid_reason = 1;
  } else if (!trade.qty) {
    invalid_reason = 3;
  } else if (!trade_ids_.insert(trade.id).second) {
    invalid_reason = 1;
  }

  return {intent,
          vwap_.snapshot(),
          opposing_price,
          Int128{executed_qty_} + reserved_qty_ + trade.qty,
          market_qty_,
          invalid_reason,
          {}};
}

std::uint8_t ExecutionEngine::AssessmentReason(
    const Assessment& assessment) const {
  if (assessment.invalid_reason) {
    return assessment.invalid_reason;
  }
  const auto& trade = assessment.intent.trade;
  if (trade.qty > config_.max_quantity) {
    return 3;
  }
  if (!assessment.arrival_vwap || assessment.arrival_vwap->notional <= 0) {
    return 5;  // No usable arrival benchmark; never substitute a later one.
  }
  if (!assessment.opposing_price) {
    return 2;
  }

  const bool buy = trade.aggressor == market_data::Aggressor::Buy;
  if (!MeetsBand(*assessment.arrival_vwap, *assessment.opposing_price, buy,
                 config_.thresholds.band_micro_bps())) {
    return 2;
  }

  if (assessment.committed_quantity * ExecutionThresholds::kParticipationScale >
      Int128{assessment.market_quantity} *
          config_.thresholds.participation_ppb()) {
    return 4;
  }
  return 0;
}

void ExecutionEngine::Decide(const Assessment& assessment,
                             ExecutionEvents& result) {
  const auto& intent = assessment.intent;
  const auto& trade = intent.trade;
  const auto reason = AssessmentReason(assessment);

  result.replies.emplace_back(order_entry::NewOrder{
      intent.order_id, trade.symbol,
      reason ? order_entry::Status::Rejected : order_entry::Status::Accepted,
      now_, trade.id,
      trade.aggressor == market_data::Aggressor::Sell ? order_entry::Side::Sell
                                                      : order_entry::Side::Buy,
      trade.qty, trade.px});

  if (reason) {
    ++rejected_;
  } else {
    ++accepted_;
  }

  // ACK means admission to the simulation, independent of the assessment.
  // Its reason code explains NewOrder's assessment. REJECT is reserved for
  // structurally invalid input, which cannot subsequently fill.
  result.replies.emplace_back(order_entry::ExecReport{
      intent.order_id, trade.ts_ns,
      static_cast<std::uint8_t>(assessment.invalid_reason ? 3 : 0), 0, 0,
      reason});
  for (const auto& report : assessment.execution_reports) {
    result.replies.emplace_back(report);
  }
}

void ExecutionEngine::FlushAssessments(ExecutionEvents& result) {
  if (closed_ || halted_ || !Warm()) {
    return;
  }
  while (!pending_assessments_.empty()) {
    const auto first = pending_assessments_.begin();
    Decide(first->second, result);
    pending_assessments_.erase(first);
  }
}

void ExecutionEngine::PublishExecutionReport(
    const order_entry::ExecReport& report, ExecutionEvents& result) {
  const auto pending = pending_assessments_.find(report.client_order_id);
  if (pending != pending_assessments_.end()) {
    pending->second.execution_reports.push_back(report);
  } else {
    result.replies.emplace_back(report);
  }
}

ExecutionEvents ExecutionEngine::Process(
    const market_data::MarketDataMessage& message) {
  const auto ts =
      std::visit([](const auto& item) { return item.ts_ns; }, message);
  if (ts < now_) {
    throw std::invalid_argument("Execution timestamps decrease");
  }
  if (closed_) {
    throw std::runtime_error("Event after session close");
  }

  now_ = ts;
  vwap_.Advance(now_);

  ExecutionEvents result;
  MatchHooks hooks;
  hooks.fill_limit = [&](const RestingOrder&, Price, Quantity available) {
    // Warm-up gates assessments, not simulated fills. HALT still pauses fills.
    return !halted_ ? available : Quantity{0};
  };

  hooks.on_event = [&](const MatchEvent& event) {
    if (const auto* trade = std::get_if<MarketTrade>(&event)) {
      vwap_.Add(trade->ts_ns, trade->px, trade->qty);
      AddQuantity(market_qty_, trade->qty);
      market_notional_ += Int128{trade->px} * trade->qty;
      result.market_trades.push_back(*trade);
    } else {
      const auto& fill = std::get<OwnFill>(event);
      reserved_qty_ -= fill.qty;
      AddQuantity(executed_qty_, fill.qty);
      executed_notional_ += Int128{fill.px} * fill.qty;

      const auto& order = matching_.orders().at(fill.order_id);
      if (const auto benchmark = vwap_.value(); benchmark && *benchmark > 0) {
        const auto direction =
            order.intent.trade.aggressor == market_data::Aggressor::Buy ? 1.0L
                                                                        : -1.0L;
        const auto fill_price = static_cast<long double>(fill.px);
        const auto slippage_bps =
            direction * (fill_price - *benchmark) / *benchmark * 10000.0L;
        slippage_qty_bps_ += slippage_bps * static_cast<long double>(fill.qty);
        AddQuantity(slippage_benchmark_qty_, fill.qty);
      }

      // Measure this fill against the pre-fill benchmark, then include its
      // actual execution in the benchmark used by subsequent fills.
      vwap_.Add(fill.ts_ns, fill.px, fill.qty);

      result.fills.push_back(fill);
      PublishExecutionReport(
          order_entry::ExecReport{
              fill.order_id, now_,
              static_cast<std::uint8_t>(fill.complete ? 1 : 2),
              fill.cumulative_qty, fill.average_px, 0},
          result);
    }
  };

  if (const auto* quote = std::get_if<market_data::Quote>(&message)) {
    if (quote->symbol != config_.symbol) {
      FlushAssessments(result);
      return result;
    }
    ++quote_count_;
    matching_.ApplyQuote(*quote, hooks);
  } else if (const auto* trade = std::get_if<market_data::Trade>(&message)) {
    if (trade->symbol != config_.symbol) {
      FlushAssessments(result);
      return result;
    }
    if (next_id_ == std::numeric_limits<std::uint64_t>::max()) {
      throw std::overflow_error("Order ID exhausted");
    }
    const OrderIntent intent{++next_id_, *trade};
    auto assessment = CaptureAssessment(intent);
    const bool valid = assessment.invalid_reason == 0;
    pending_assessments_.emplace(intent.order_id, std::move(assessment));

    // Snapshot and assess before this order can alter liquidity or VWAP.
    FlushAssessments(result);
    if (valid) {
      AddQuantity(reserved_qty_, trade->qty);
      matching_.Submit(intent, now_, hooks);
    }
  } else if (const auto* control =
                 std::get_if<market_data::SessionControl>(&message)) {
    if (control->state == market_data::SessionState::Close) {
      closed_ = true;
    } else if (control->state == market_data::SessionState::Halt) {
      halted_ = true;
    } else if (control->state == market_data::SessionState::Open) {
      halted_ = false;
    } else {
      throw std::invalid_argument("Unknown session state");
    }
  }

  FlushAssessments(result);
  if (!closed_ && !halted_) {
    // Resume eligible resting orders after session controls reopen execution.
    matching_.Match(now_, hooks);
  }

  return result;
}

void ExecutionEngine::Report(std::ostream& out) const {
  out << "=== SLIPSTREAM EXECUTION REPORT ===\n"
      << "market qty          " << market_qty_ << '\n'
      << "executed qty        " << executed_qty_ << '\n'
      << "resting qty         " << reserved_qty_ << '\n'
      << "accepted/rejected   " << accepted_ << '/' << rejected_ << '\n'
      << "deferred assessments " << pending_assessments_.size() << '\n';

  out << "avg fill price      ";
  if (executed_qty_) {
    out << static_cast<long double>(executed_notional_) /
               static_cast<long double>(executed_qty_) / kPriceScale;
  } else {
    out << "N/A";
  }

  out << "\nsession VWAP        ";
  const auto vwap_quantity = Int128{market_qty_} + executed_qty_;
  if (vwap_quantity > 0) {
    const auto vwap_notional = market_notional_ + executed_notional_;
    out << static_cast<long double>(vwap_notional) /
               static_cast<long double>(vwap_quantity) / kPriceScale;
  } else {
    out << "N/A";
  }

  out << "\nrolling VWAP        ";
  if (const auto value = vwap_.value()) {
    out << *value / kPriceScale;
  } else {
    out << "N/A";
  }

  out << "\nslippage vs VWAP bps ";
  if (slippage_benchmark_qty_) {
    out << slippage_qty_bps_ /
               static_cast<long double>(slippage_benchmark_qty_);
  } else {
    out << "N/A";
  }

  out << "\nparticipation       ";
  if (market_qty_) {
    out << static_cast<long double>(executed_qty_) /
               static_cast<long double>(market_qty_);
  } else {
    out << "N/A";
  }
  out << " (cap " << config_.thresholds.ParticipationText() << ")\n";
}

}  // namespace slipstream
