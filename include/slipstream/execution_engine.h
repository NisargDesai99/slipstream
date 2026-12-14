#ifndef SLIPSTREAM_EXECUTION_ENGINE_H
#define SLIPSTREAM_EXECUTION_ENGINE_H

#include <slipstream/analytics/matching_engine.h>
#include <slipstream/analytics/vwap.h>
#include <slipstream/execution_thresholds.h>
#include <slipstream/order_entry.h>

#include <cstdint>
#include <map>
#include <optional>
#include <ostream>
#include <set>

namespace slipstream {

struct ExecutionConfig {
  Symbol symbol;
  TimestampNs origin;
  TimestampNs window_ns;
  Quantity max_quantity;
  ExecutionThresholds thresholds;
};

struct ExecutionEvents {
  std::vector<MarketTrade> market_trades;
  std::vector<OwnFill> fills;
  std::vector<order_entry::OrderEntryMessage> replies;
};

class ExecutionEngine {
 public:
  explicit ExecutionEngine(ExecutionConfig config);

  ExecutionEvents Process(const market_data::MarketDataMessage& message);
  void Report(std::ostream& out) const;

  const MatchingEngine& matching() const { return matching_; }

  // Includes both external/external executions and our actual fills.
  const analytics::Vwap& vwap() const { return vwap_; }

  // External/external volume only, used as the participation denominator.
  std::uint64_t market_quantity() const { return market_qty_; }

  std::uint64_t executed_quantity() const { return executed_qty_; }

  std::uint64_t reserved_quantity() const { return reserved_qty_; }

  std::size_t deferred_count() const { return pending_assessments_.size(); }

 private:
  struct Assessment {
    OrderIntent intent;
    std::optional<analytics::VwapSnapshot> arrival_vwap;
    std::optional<Price> opposing_price;
    Int128 committed_quantity;
    std::uint64_t market_quantity;
    std::uint8_t invalid_reason = 0;
    std::vector<order_entry::ExecReport> execution_reports;
  };

  ExecutionConfig config_;
  MatchingEngine matching_;
  analytics::Vwap vwap_;
  // Engine-owned snapshots and reports, ordered by arrival-assigned order ID.
  std::map<std::uint64_t, Assessment> pending_assessments_;
  std::set<std::int64_t> trade_ids_;
  TimestampNs now_;
  std::uint64_t next_id_ = 0;
  std::uint64_t quote_count_ = 0;
  std::uint64_t market_qty_ = 0;
  std::uint64_t executed_qty_ = 0;
  std::uint64_t reserved_qty_ = 0;
  std::uint64_t accepted_ = 0;
  std::uint64_t rejected_ = 0;
  Int128 market_notional_ = 0;
  Int128 executed_notional_ = 0;
  // Only fills with a positive pre-fill VWAP contribute to average slippage.
  std::uint64_t slippage_benchmark_qty_ = 0;
  long double slippage_qty_bps_ = 0;

  bool halted_ = false;
  bool closed_ = false;

  bool Warm() const;
  Assessment CaptureAssessment(const OrderIntent& intent);
  std::uint8_t AssessmentReason(const Assessment& assessment) const;
  void Decide(const Assessment& assessment, ExecutionEvents& result);
  void FlushAssessments(ExecutionEvents& result);
  void PublishExecutionReport(const order_entry::ExecReport& report,
                              ExecutionEvents& result);
};
}  // namespace slipstream

#endif
