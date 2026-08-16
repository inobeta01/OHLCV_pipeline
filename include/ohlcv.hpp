#pragma once
#ifndef OHLCV_HPP
#define OHLCV_HPP

#include <cstdint>
#include <string>
#include <vector>
#include "types.hpp"

// ── Single OHLCV bar ────────────────────────────────────────────────────────
// Prices are FixedPrice (integer ticks) to avoid float precision issues
// in the validation hot path.  Timestamps are Unix epoch seconds (UTC).

struct OHLCVBar {
    int64_t    timestamp = 0;    // Unix epoch seconds, UTC
    FixedPrice open;
    FixedPrice high;
    FixedPrice low;
    FixedPrice close;
    int64_t    volume    = 0;

    size_t     source_row = 0;   // 1-indexed row in original CSV (for audit)
};

// ── Validation result attached to each bar ──────────────────────────────────

struct BarValidation {
    size_t                   source_row = 0;
    bool                     quarantined = false;  // true if any HARD rule failed
    std::vector<RuleResult>  violations;           // all rule failures (HARD + SOFT)
};

// ── Per-ticker dataset ──────────────────────────────────────────────────────

struct TickerData {
    std::string             symbol;
    std::string             venue;       // exchange / data source
    std::vector<OHLCVBar>   bars;
};

// ── Validation output ───────────────────────────────────────────────────────

struct ValidationOutput {
    std::string               symbol;
    std::vector<OHLCVBar>     clean_bars;        // bars that passed all HARD rules
    std::vector<OHLCVBar>     quarantined_bars;  // bars that failed ≥1 HARD rule
    std::vector<BarValidation> validations;      // per-bar detailed results
};

#endif  // OHLCV_HPP