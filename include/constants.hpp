#pragma once
#ifndef CONSTANTS_HPP
#define CONSTANTS_HPP

#include <cstdint>

namespace ohlcv {

// ── Bar interval ────────────────────────────────────────────────────────────
// Default expected bar interval in seconds.  86400 = 1 day.
constexpr int64_t DEFAULT_BAR_INTERVAL_SEC = 86400;

// Maximum allowable gap between consecutive bars before flagging.
// 4 days covers weekends + 1 extra day tolerance for US holidays.
constexpr int64_t MAX_GAP_TOLERANCE_SEC = 4 * 86400;

// ── Outlier detection (SOFT rule defaults — tunable) ────────────────────────
// MAD-based z-score cutoff for bar-to-bar log-return outlier detection.
constexpr double RETURN_ZSCORE_CUTOFF = 5.0;

// Volume spike/drop multiplier relative to rolling median.
constexpr double VOLUME_ANOMALY_MULTIPLIER = 10.0;

// Rolling window size for volume anomaly detection.
constexpr int VOLUME_ROLLING_WINDOW = 20;

// ── Stale price ─────────────────────────────────────────────────────────────
// Number of consecutive identical OHLC bars that triggers a stale-price flag.
constexpr int STALE_PRICE_CONSECUTIVE_BARS = 3;

// ── Version ─────────────────────────────────────────────────────────────────
constexpr const char* RULESET_VERSION = "1.0.0";
constexpr const char* PIPELINE_VERSION = "1.0.0";

}  // namespace ohlcv

#endif  // CONSTANTS_HPP
