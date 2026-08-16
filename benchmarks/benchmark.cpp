// ── OHLCV Pipeline Benchmark ────────────────────────────────────────────────
// Measures throughput (bars/second) for the parser and validator.

#include "parser.hpp"
#include "validator.hpp"
#include "types.hpp"

#include <chrono>
#include <iostream>
#include <iomanip>
#include <vector>
#include <cmath>

static TickerData generate_synthetic(int n) {
    TickerData td;
    td.symbol = "BENCH";
    td.venue  = "SYNTHETIC";
    for (int i = 0; i < n; ++i) {
        OHLCVBar bar;
        bar.timestamp  = 1700000000 + i * 86400;
        double p = 100.0 + std::sin(i * 0.01) * 20.0;
        bar.open  = FixedPrice::from_double(p);
        bar.high  = FixedPrice::from_double(p + 2.0);
        bar.low   = FixedPrice::from_double(p - 1.5);
        bar.close = FixedPrice::from_double(p + 0.5);
        bar.volume = 1000000 + (i % 100) * 10000;
        bar.source_row = static_cast<size_t>(i + 2);
        td.bars.push_back(bar);
    }
    return td;
}

int main() {
    std::cout << "\n══════════════════════════════════════════════════════════════\n";
    std::cout << "  OHLCV Pipeline — Benchmark\n";
    std::cout << "══════════════════════════════════════════════════════════════\n\n";

    const std::vector<int> sizes = {1000, 10000, 100000, 500000};

    for (int n : sizes) {
        auto data = generate_synthetic(n);

        // Benchmark validation
        auto t0 = std::chrono::high_resolution_clock::now();
        auto output = ohlcv::validate(data);
        auto t1 = std::chrono::high_resolution_clock::now();

        double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        double bars_per_sec = static_cast<double>(n) / (ms / 1000.0);

        std::cout << "  " << std::setw(7) << n << " bars | "
                  << std::fixed << std::setprecision(1)
                  << std::setw(8) << ms << " ms | "
                  << std::setw(12) << static_cast<int64_t>(bars_per_sec) << " bars/sec | "
                  << "clean=" << output.clean_bars.size()
                  << " quar=" << output.quarantined_bars.size() << "\n";
    }

    std::cout << "\n══════════════════════════════════════════════════════════════\n\n";
    return 0;
}
