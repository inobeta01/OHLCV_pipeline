#pragma once
#ifndef TYPES_HPP
#define TYPES_HPP

#include <cstdint>
#include <cmath>
#include <string>
#include <stdexcept>

// ── Fixed-Point Price ────────────────────────────────────────────────────────
// Prices stored as integer ticks (price × PRICE_MULTIPLIER) to eliminate
// IEEE 754 binary rounding artifacts in the validation path.
// Float conversion only happens at the very edge (display / ML features).

static constexpr int64_t PRICE_MULTIPLIER = 10000;

struct FixedPrice {
    int64_t ticks = 0;   // raw tick value = price * PRICE_MULTIPLIER

    FixedPrice() = default;
    explicit FixedPrice(int64_t t) : ticks(t) {}

    /// Convert a double price to fixed-point (used only at ingestion boundary).
    static FixedPrice from_double(double price) {
        return FixedPrice(static_cast<int64_t>(std::round(price * PRICE_MULTIPLIER)));
    }

    /// Convert back to double (used only at output boundary).
    [[nodiscard]] double to_double() const {
        return static_cast<double>(ticks) / PRICE_MULTIPLIER;
    }

    // ── Comparison operators ────────────────────────────────────────────────
    bool operator==(const FixedPrice& o) const { return ticks == o.ticks; }
    bool operator!=(const FixedPrice& o) const { return ticks != o.ticks; }
    bool operator< (const FixedPrice& o) const { return ticks <  o.ticks; }
    bool operator<=(const FixedPrice& o) const { return ticks <= o.ticks; }
    bool operator> (const FixedPrice& o) const { return ticks >  o.ticks; }
    bool operator>=(const FixedPrice& o) const { return ticks >= o.ticks; }

    // ── Arithmetic (for return calculations etc.) ───────────────────────────
    FixedPrice operator+(const FixedPrice& o) const { return FixedPrice(ticks + o.ticks); }
    FixedPrice operator-(const FixedPrice& o) const { return FixedPrice(ticks - o.ticks); }

    /// Check if price is strictly positive.
    [[nodiscard]] bool is_positive() const { return ticks > 0; }

    /// Check if price is zero.
    [[nodiscard]] bool is_zero() const { return ticks == 0; }
};

// ── Validation Severity ─────────────────────────────────────────────────────

enum class Severity {
    HARD,   // Row is quarantined — never passes through
    SOFT    // Row is flagged but passes through
};

// ── Rule Result ─────────────────────────────────────────────────────────────

struct RuleResult {
    bool     passed   = true;
    std::string rule_id;
    std::string reason;
    Severity severity = Severity::HARD;
};

#endif  // TYPES_HPP
