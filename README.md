# OHLCV Pipeline

**Stage 1** of a quantitative trading infrastructure — the data validation layer. This pipeline ingests raw OHLCV (Open/High/Low/Close/Volume) market data, validates every bar against a strict rule engine, quarantines bad records with auditable reason codes, and produces clean, versioned datasets that downstream stages depend on.

> Silent bad data is the primary risk this project defends against. A validator that passes garbage is worse than no validator at all.

## Where This Fits

```
┌─────────────────────────────────────────────────────────────────────────────┐
│                     Quantitative Trading Infrastructure                     │
├────────────┬───────────────┬──────────────┬─────────────┬───────────────────┤
│  Stage 1   │   Stage 2     │   Stage 3    │  Stage 4    │    Stage 5        │
│            │               │              │             │                   │
│  OHLCV     │   Feature     │   Signal     │  Backtest   │    Execution      │
│  Validator │   Engineering │   Generation │  Engine     │    & Risk         │
│  ──YOU─    │               │              │             │                   │
│  ARE HERE  │               │              │             │                   │
│            │               │              │             │                   │
│  raw CSV → │  validated  → │  features  → │  signals  → │   orders →        │
│  validate  │  indicators   │  predict     │  simulate   │   execute         │
│  clean out │  normalize    │  rank        │  PnL/risk   │   monitor         │
└────────────┴───────────────┴──────────────┴─────────────┴───────────────────┘
```

Every downstream stage trusts that its input has been validated. If this stage passes garbage, the entire pipeline produces unreliable results — bad features, false signals, misleading backtests, and real capital losses.

## How It Works

### Mechanism

```
                         ┌──────────────────┐
   Yahoo Finance ───────►│  Python Fetcher  │──── data/raw/*.csv
   (or any feed)         └──────────────────┘         │
                                                      ▼
                                              ┌──────────────┐
                                              │  CSV Parser   │  Schema validation
                                              │               │  FixedPrice conversion
                                              │               │  SHA-256 hashing
                                              └──────┬───────┘
                                                     │
                                                     ▼
                                              ┌──────────────┐
                                              │  Rule Engine  │  6 HARD + 4 SOFT rules
                                              │               │  Per-bar classification
                                              │               │  Reason codes
                                              └──────┬───────┘
                                                     │
                                          ┌──────────┴──────────┐
                                          ▼                     ▼
                                   ┌─────────────┐     ┌──────────────┐
                                   │  Clean Bars  │     │  Quarantined │
                                   │  validated/  │     │  quarantine/ │
                                   └─────────────┘     └──────────────┘
                                          │
                                          ▼
                                   ┌─────────────┐
                                   │  Manifest    │  JSON: hashes, versions,
                                   │  manifest.json│  counts, git commit
                                   └─────────────┘
```

1. **Ingest** — Python fetcher pulls daily OHLCV bars from Yahoo Finance (pluggable for any vendor feed). Raw CSVs are written to `data/raw/` and kept byte-identical to source for auditability.

2. **Parse** — C++ parser reads CSVs, validates schema (required columns, correct types), converts float prices to **fixed-point integer ticks** (price × 10,000) to eliminate IEEE 754 rounding in the validation path, and computes SHA-256 file hashes for the run manifest.

3. **Validate** — Every bar passes through 10 rules classified as HARD (quarantine) or SOFT (flag but pass). Rules run vectorized — no row-wise Python loops. The validator is deterministic: same input + config = identical output, with no wall-clock dependencies.

4. **Partition** — Bars that fail any HARD rule are quarantined with violation reason codes. They are **never dropped or auto-fixed**. SOFT violations are flagged on bars that still pass through.

5. **Report** — A JSON run manifest records input file SHA-256 hashes, rule-set version, pipeline version, git commit SHA, and per-rule pass/quarantine/flag counts. This makes every research result traceable to an exact dataset version.

## Design Principles

| Principle | Implementation |
|-----------|----------------|
| **Fail loud, not silent** | Bad rows quarantined with reason codes, never `dropna()`/`fillna()` |
| **Fixed-point arithmetic** | Prices as int64 ticks (×10,000) — float only at display boundary |
| **Deterministic** | No wall-clock logic in validation, sorted file discovery |
| **Idempotent** | Re-running on validated data is a no-op |
| **Auditable** | SHA-256 hashes, git commit, rule-set version in every manifest |
| **Point-in-time correct** | No look-ahead bias in validation or adjustment logic |

## Quick Start

```bash
# Install Python dependencies
pip install -r requirements.txt

# One-shot: fetch + validate
./run.sh AAPL MSFT GOOGL

# Or step-by-step:
python3 data/raw/fetcher.py --tickers AAPL MSFT GOOGL
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel $(nproc)
./build/ohlcv_pipeline
```

## Run Modes

The `run.sh` script supports multiple modes for different use cases:

### One-shot (default)
```bash
./run.sh AAPL MSFT GOOGL           # fetch + validate
./run.sh --validate-only            # skip fetch, validate existing CSVs
./run.sh --fetch-only TSLA NVDA     # fetch only, no validation
./run.sh --dirty                    # validate injected test data
```

### Continuous mode (for live feeds / scheduled re-validation)
```bash
./run.sh --continuous --interval 300 AAPL        # every 5 min
./run.sh --continuous --max-runs 12 --quiet       # 12 runs, cron-safe
./run.sh --continuous --interval 60 --quiet &     # background service
```

### Build & test
```bash
./run.sh --test                     # build + run test suite
./run.sh --bench                    # build + run benchmarks
./run.sh --rebuild                  # force rebuild before running
```

### Pipeline integration
```bash
# Chain with downstream stages:
./run.sh --validate-only --quiet && \
  python3 features/generate.py && \
  python3 signals/predict.py

# Exit codes:
#   0 — all files validated successfully
#   1 — one or more files had parse/validation errors
#   2 — configuration or build error
```

## Validation Rules

### HARD Rules (quarantine the bar)

| Rule ID | Description |
|---------|-------------|
| `OHLC_CONSISTENCY` | low ≤ open,close,high; high ≥ open,close,low; low ≤ high |
| `PRICE_POSITIVE` | All prices > 0 (configurable whitelist for futures/spreads) |
| `VOLUME_NON_NEGATIVE` | Volume ≥ 0 |
| `TIMESTAMP_ALIGNMENT` | No gaps exceeding tolerance (default: 4 days) |
| `NO_DUPLICATE_KEYS` | No duplicate (symbol, venue, timestamp) keys |
| `MONOTONIC_TIMESTAMPS` | Strictly increasing timestamps within partition |

### SOFT Rules (flag but pass through)

| Rule ID | Description |
|---------|-------------|
| `RETURN_OUTLIER` | MAD-based z-score on bar-to-bar log returns (robust to fat tails) |
| `VOLUME_ANOMALY` | Spike/drop vs rolling median (not mean) |
| `STALE_PRICE` | N consecutive identical OHLC bars during active session |
| `ZERO_VOLUME_FLAG` | Zero volume flagged for review |

## Output

```
data/
├── raw/                # Untouched vendor data (byte-identical to source)
│   ├── AAPL_clean.csv
│   └── dirty/          # Injected bad data for testing
├── validated/          # Clean bars (passed all HARD rules)
│   └── AAPL_validated.csv
├── quarantine/         # Bad rows with violation reason codes
│   └── AAPL_quarantine.csv
└── manifest.json       # Run manifest (hashes, versions, counts)
```

## Testing

```bash
./run.sh --test
# or:  cd build && ctest --output-on-failure
```

Three-tier testing per HARD rule: **good case**, **bad case**, **boundary/edge case**.

## Benchmarks

```bash
./run.sh --bench
# or:  ./build/ohlcv_bench
```

## Project Structure

```
├── include/            # C++ headers
│   ├── ohlcv.hpp       # Core data structures (FixedPrice bars)
│   ├── types.hpp       # FixedPrice, Severity, RuleResult
│   ├── constants.hpp   # Thresholds & config defaults
│   ├── parser.hpp      # CSV parsing API
│   ├── validator.hpp   # Rule engine API
│   └── reporter.hpp    # Output & manifest API
├── src/
│   ├── main.cpp        # Pipeline entry point
│   ├── parser/         # CSV parser + SHA-256
│   ├── validator/      # Rule engine (6 HARD + 4 SOFT)
│   └── reporter/       # CSV/JSON output + summary
├── tests/
│   ├── fixtures/       # Deterministic test CSV files
│   ├── test_parser.cpp
│   ├── test_validator.cpp
│   └── test_integration.cpp
├── benchmarks/
│   └── benchmark.cpp
├── data/
│   └── raw/
│       └── fetcher.py  # Yahoo Finance data fetcher
├── CMakeLists.txt
├── run.sh              # Pipeline runner (one-shot / continuous)
├── requirements.txt    # Python dependencies
├── CLAUDE.md           # Project rules & conventions
└── README.md
```

## Requirements

- **C++17** compiler (GCC 9+, Clang 10+)
- **CMake** 3.16+
- **Python 3.8+** with `yfinance`, `pandas` (for data fetching only)

## License

Internal / proprietary. Not for redistribution.
