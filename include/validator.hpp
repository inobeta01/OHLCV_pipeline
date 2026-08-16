#pragma once
#ifndef VALIDATOR_HPP
#define VALIDATOR_HPP

#include <string>
#include <vector>
#include <functional>
#include "ohlcv.hpp"
#include "types.hpp"

namespace ohlcv {

// ── Rule IDs (string constants for stable references) ───────────────────────

namespace rule {
    constexpr const char* OHLC_CONSISTENCY      = "OHLC_CONSISTENCY";
    constexpr const char* PRICE_POSITIVE        = "PRICE_POSITIVE";
    constexpr const char* VOLUME_NON_NEGATIVE   = "VOLUME_NON_NEGATIVE";
    constexpr const char* TIMESTAMP_ALIGNMENT   = "TIMESTAMP_ALIGNMENT";
    constexpr const char* NO_DUPLICATE_KEYS     = "NO_DUPLICATE_KEYS";
    constexpr const char* MONOTONIC_TIMESTAMPS  = "MONOTONIC_TIMESTAMPS";
    constexpr const char* RETURN_OUTLIER        = "RETURN_OUTLIER";
    constexpr const char* VOLUME_ANOMALY        = "VOLUME_ANOMALY";
    constexpr const char* STALE_PRICE           = "STALE_PRICE";
    constexpr const char* ZERO_VOLUME_FLAG      = "ZERO_VOLUME_FLAG";
}

// ── Validation Rule ─────────────────────────────────────────────────────────

struct ValidationRule {
    std::string rule_id;
    std::string description;
    Severity    severity;
};

// ── Rule Registry ───────────────────────────────────────────────────────────

/// Returns the full list of registered validation rules.
const std::vector<ValidationRule>& get_rule_registry();

// ── Validator ───────────────────────────────────────────────────────────────

/// Configuration for the validator (thresholds, toggles).
struct ValidatorConfig {
    double  return_zscore_cutoff      = 5.0;
    double  volume_anomaly_multiplier = 10.0;
    int     volume_rolling_window     = 20;
    int     stale_price_consecutive   = 3;
    int64_t expected_bar_interval     = 86400;
    int64_t max_gap_tolerance         = 4 * 86400;
    bool    allow_negative_prices     = false;  // whitelist for futures/spreads
};

/// Run the full validation rule set against a TickerData.
/// Returns a ValidationOutput with clean/quarantined partitioning.
ValidationOutput validate(const TickerData& ticker_data,
                          const ValidatorConfig& config = {});

}  // namespace ohlcv

#endif  // VALIDATOR_HPP
