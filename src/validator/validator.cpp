#include "validator.hpp"
#include "constants.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <set>
#include <tuple>

namespace ohlcv {

// ── Rule Registry ───────────────────────────────────────────────────────────

const std::vector<ValidationRule>& get_rule_registry() {
    static const std::vector<ValidationRule> registry = {
        // HARD rules — quarantine the bar
        { rule::OHLC_CONSISTENCY,     "low <= open,close,high; high >= open,close,low; low <= high", Severity::HARD },
        { rule::PRICE_POSITIVE,       "All prices must be > 0 (unless negative-price whitelisted)",  Severity::HARD },
        { rule::VOLUME_NON_NEGATIVE,  "Volume must be >= 0",                                         Severity::HARD },
        { rule::TIMESTAMP_ALIGNMENT,  "Timestamps must align to expected bar interval",              Severity::HARD },
        { rule::NO_DUPLICATE_KEYS,    "No duplicate (symbol, venue, timestamp) keys",                Severity::HARD },
        { rule::MONOTONIC_TIMESTAMPS, "Timestamps must be strictly increasing within partition",     Severity::HARD },

        // SOFT rules — flag but pass through
        { rule::RETURN_OUTLIER,       "Bar-to-bar log-return exceeds MAD-based z-score cutoff",      Severity::SOFT },
        { rule::VOLUME_ANOMALY,       "Volume spike/drop relative to rolling median",                Severity::SOFT },
        { rule::STALE_PRICE,          "N consecutive identical OHLC bars (stale data)",              Severity::SOFT },
        { rule::ZERO_VOLUME_FLAG,     "Zero volume during expected active session",                  Severity::SOFT },
    };
    return registry;
}

// ── Helper: MAD-based z-score ───────────────────────────────────────────────
// Median Absolute Deviation is more robust to fat tails than standard deviation.

namespace {

double median(std::vector<double> v) {
    if (v.empty()) return 0.0;
    size_t n = v.size();
    std::nth_element(v.begin(), v.begin() + static_cast<long>(n / 2), v.end());
    if (n % 2 != 0) return v[n / 2];
    double upper = v[n / 2];
    std::nth_element(v.begin(), v.begin() + static_cast<long>(n / 2 - 1), v.end());
    return (v[n / 2 - 1] + upper) / 2.0;
}

/// Compute MAD-based z-score for the last value in a series.
double mad_zscore(const std::vector<double>& values, double value) {
    if (values.size() < 5) return 0.0;  // not enough data

    double med = median(std::vector<double>(values));
    std::vector<double> abs_devs;
    abs_devs.reserve(values.size());
    for (double v : values) {
        abs_devs.push_back(std::abs(v - med));
    }
    double mad = median(abs_devs);

    // MAD = 0 means all values identical — any deviation is infinite
    if (mad < 1e-12) {
        return (std::abs(value - med) < 1e-12) ? 0.0 : 999.0;
    }

    // Scale factor 1.4826 makes MAD consistent with stddev for normal distributions
    return std::abs(value - med) / (mad * 1.4826);
}

}  // anonymous namespace

// ── Validation Engine ───────────────────────────────────────────────────────

ValidationOutput validate(const TickerData& ticker_data,
                          const ValidatorConfig& config) {
    ValidationOutput output;
    output.symbol = ticker_data.symbol;

    const auto& bars = ticker_data.bars;
    if (bars.empty()) return output;

    // ── Pre-pass: detect duplicates ─────────────────────────────────────────
    std::set<int64_t> seen_timestamps;
    std::set<int64_t> duplicate_timestamps;
    for (const auto& bar : bars) {
        if (!seen_timestamps.insert(bar.timestamp).second) {
            duplicate_timestamps.insert(bar.timestamp);
        }
    }

    // ── Pre-pass: compute log returns for outlier detection ──────────────────
    std::vector<double> log_returns;
    log_returns.reserve(bars.size());
    log_returns.push_back(0.0);  // first bar has no prior return
    for (size_t i = 1; i < bars.size(); ++i) {
        double prev_close = bars[i-1].close.to_double();
        double curr_close = bars[i].close.to_double();
        if (prev_close > 0.0 && curr_close > 0.0) {
            log_returns.push_back(std::log(curr_close / prev_close));
        } else {
            log_returns.push_back(0.0);
        }
    }

    // ── Main validation loop ────────────────────────────────────────────────

    for (size_t i = 0; i < bars.size(); ++i) {
        const auto& bar = bars[i];
        BarValidation bv;
        bv.source_row = bar.source_row;

        // ── HARD Rule 1: OHLC Consistency ───────────────────────────────────
        {
            bool ok = (bar.low <= bar.open)  && (bar.low <= bar.close) &&
                      (bar.low <= bar.high)  && (bar.high >= bar.open) &&
                      (bar.high >= bar.close) && (bar.low <= bar.high);
            if (!ok) {
                bv.violations.push_back({false, rule::OHLC_CONSISTENCY,
                    "OHLC constraint breach: low=" + std::to_string(bar.low.to_double()) +
                    " high=" + std::to_string(bar.high.to_double()) +
                    " open=" + std::to_string(bar.open.to_double()) +
                    " close=" + std::to_string(bar.close.to_double()),
                    Severity::HARD});
            }
        }

        // ── HARD Rule 2: Price Positive ─────────────────────────────────────
        if (!config.allow_negative_prices) {
            if (!bar.open.is_positive() || !bar.high.is_positive() ||
                !bar.low.is_positive()  || !bar.close.is_positive()) {
                bv.violations.push_back({false, rule::PRICE_POSITIVE,
                    "Non-positive price detected: open=" + std::to_string(bar.open.to_double()) +
                    " high=" + std::to_string(bar.high.to_double()) +
                    " low=" + std::to_string(bar.low.to_double()) +
                    " close=" + std::to_string(bar.close.to_double()),
                    Severity::HARD});
            }
        }

        // ── HARD Rule 3: Volume Non-Negative ────────────────────────────────
        if (bar.volume < 0) {
            bv.violations.push_back({false, rule::VOLUME_NON_NEGATIVE,
                "Negative volume: " + std::to_string(bar.volume),
                Severity::HARD});
        }

        // ── HARD Rule 4: Timestamp Alignment ────────────────────────────────
        if (i > 0) {
            int64_t gap = bar.timestamp - bars[i-1].timestamp;
            if (gap > config.max_gap_tolerance) {
                bv.violations.push_back({false, rule::TIMESTAMP_ALIGNMENT,
                    "Timestamp gap of " + std::to_string(gap) + "s exceeds tolerance (" +
                    std::to_string(config.max_gap_tolerance) + "s). Previous=" +
                    std::to_string(bars[i-1].timestamp) + " Current=" +
                    std::to_string(bar.timestamp),
                    Severity::HARD});
            }
        }

        // ── HARD Rule 5: No Duplicate Keys ──────────────────────────────────
        if (duplicate_timestamps.count(bar.timestamp)) {
            bv.violations.push_back({false, rule::NO_DUPLICATE_KEYS,
                "Duplicate timestamp: " + std::to_string(bar.timestamp),
                Severity::HARD});
        }

        // ── HARD Rule 6: Monotonic Timestamps ───────────────────────────────
        if (i > 0 && bar.timestamp <= bars[i-1].timestamp) {
            bv.violations.push_back({false, rule::MONOTONIC_TIMESTAMPS,
                "Non-monotonic timestamp: " + std::to_string(bar.timestamp) +
                " <= previous " + std::to_string(bars[i-1].timestamp),
                Severity::HARD});
        }

        // ── SOFT Rule 7: Return Outlier ─────────────────────────────────────
        if (i >= 5) {
            // Use a trailing window of returns for MAD calculation
            size_t window_start = (i > 50) ? i - 50 : 0;
            std::vector<double> window(log_returns.begin() + static_cast<long>(window_start),
                                       log_returns.begin() + static_cast<long>(i));
            double zscore = mad_zscore(window, log_returns[i]);
            if (zscore > config.return_zscore_cutoff) {
                bv.violations.push_back({false, rule::RETURN_OUTLIER,
                    "Log-return z-score=" + std::to_string(zscore) +
                    " exceeds cutoff=" + std::to_string(config.return_zscore_cutoff),
                    Severity::SOFT});
            }
        }

        // ── SOFT Rule 8: Volume Anomaly ─────────────────────────────────────
        if (i >= static_cast<size_t>(config.volume_rolling_window)) {
            std::vector<double> vol_window;
            vol_window.reserve(static_cast<size_t>(config.volume_rolling_window));
            for (size_t j = i - static_cast<size_t>(config.volume_rolling_window); j < i; ++j) {
                vol_window.push_back(static_cast<double>(bars[j].volume));
            }
            double vol_med = median(vol_window);
            double vol = static_cast<double>(bar.volume);
            if (vol_med > 0 && (vol > vol_med * config.volume_anomaly_multiplier ||
                                vol < vol_med / config.volume_anomaly_multiplier)) {
                bv.violations.push_back({false, rule::VOLUME_ANOMALY,
                    "Volume anomaly: volume=" + std::to_string(bar.volume) +
                    " median=" + std::to_string(static_cast<int64_t>(vol_med)),
                    Severity::SOFT});
            }
        }

        // ── SOFT Rule 9: Stale Price ────────────────────────────────────────
        if (i >= static_cast<size_t>(config.stale_price_consecutive)) {
            bool stale = true;
            for (int k = 1; k <= config.stale_price_consecutive; ++k) {
                const auto& prev = bars[i - static_cast<size_t>(k)];
                if (prev.open != bar.open || prev.high != bar.high ||
                    prev.low  != bar.low  || prev.close != bar.close) {
                    stale = false;
                    break;
                }
            }
            if (stale) {
                bv.violations.push_back({false, rule::STALE_PRICE,
                    "Stale price: " + std::to_string(config.stale_price_consecutive) +
                    " consecutive identical OHLC bars",
                    Severity::SOFT});
            }
        }

        // ── SOFT Rule 10: Zero Volume Flag ──────────────────────────────────
        if (bar.volume == 0) {
            bv.violations.push_back({false, rule::ZERO_VOLUME_FLAG,
                "Zero volume bar",
                Severity::SOFT});
        }

        // ── Partition: quarantine vs clean ──────────────────────────────────
        bool has_hard = false;
        for (const auto& v : bv.violations) {
            if (v.severity == Severity::HARD) {
                has_hard = true;
                break;
            }
        }

        bv.quarantined = has_hard;
        output.validations.push_back(bv);

        if (has_hard) {
            output.quarantined_bars.push_back(bar);
        } else {
            output.clean_bars.push_back(bar);
        }
    }

    return output;
}

}  // namespace ohlcv
