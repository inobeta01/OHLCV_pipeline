#!/bin/bash
# ── OHLCV Pipeline Runner ────────────────────────────────────────────────────
# This validator is Stage 1 in a larger quant infrastructure pipeline.
# It can run as a one-shot batch job or in continuous mode for live feeds.
#
# Usage:
#   ./run.sh                                    # one-shot, default tickers
#   ./run.sh AAPL MSFT GOOGL                    # one-shot, custom tickers
#   ./run.sh --continuous --interval 300        # re-fetch & validate every 5 min
#   ./run.sh --dirty                            # validate dirty/test data
#   ./run.sh --validate-only                    # skip fetch, validate existing CSVs
#   ./run.sh --fetch-only AAPL MSFT             # fetch only, no validation
#   ./run.sh --rebuild                          # force rebuild C++ pipeline
#   ./run.sh --test                             # build & run tests
#   ./run.sh --bench                            # build & run benchmarks
#   ./run.sh --help                             # show this help
# ─────────────────────────────────────────────────────────────────────────────
set -euo pipefail

# ── Defaults ─────────────────────────────────────────────────────────────────
CONTINUOUS=false
INTERVAL=600           # seconds between continuous runs (default: 10 min)
DIRTY=false
VALIDATE_ONLY=false
FETCH_ONLY=false
REBUILD=false
RUN_TESTS=false
RUN_BENCH=false
TICKERS=""
EXTRA_VALIDATE_ARGS=""
MAX_RUNS=0             # 0 = infinite in continuous mode
QUIET=false

# ── Arg Parsing ──────────────────────────────────────────────────────────────
show_help() {
    cat <<'EOF'
═══════════════════════════════════════════════════════════════
  OHLCV Pipeline — Stage 1: Data Validation
═══════════════════════════════════════════════════════════════

  This validator is the first stage in a quantitative trading
  infrastructure. It produces clean, versioned datasets that
  downstream stages (feature engineering, signal generation,
  backtesting, execution) depend on.

USAGE:
  ./run.sh [FLAGS] [TICKERS...]

FLAGS:
  --continuous         Run in continuous loop (fetch → validate → sleep)
  --interval SEC       Seconds between continuous runs  (default: 600)
  --max-runs N         Stop after N runs in continuous mode (0 = infinite)
  --dirty              Validate data/raw/dirty/ instead of data/raw/
  --validate-only      Skip data fetching, validate existing CSVs
  --fetch-only         Fetch data only, skip validation
  --rebuild            Force rebuild of C++ pipeline before running
  --test               Build and run the test suite, then exit
  --bench              Build and run benchmarks, then exit
  --quiet              Suppress banner output (for cron / pipeline use)
  --help               Show this help

EXAMPLES:
  ./run.sh AAPL MSFT GOOGL                       One-shot with custom tickers
  ./run.sh --continuous --interval 300 AAPL       Re-validate AAPL every 5 min
  ./run.sh --validate-only --dirty                Validate injected bad data
  ./run.sh --fetch-only TSLA NVDA                 Fetch only, no validation
  ./run.sh --continuous --max-runs 12 --quiet     12 runs, no banner (cron-safe)

PIPELINE INTEGRATION:
  In a larger quant infrastructure, chain this stage with downstream:

    ./run.sh --validate-only --quiet && \
      python3 features/generate.py && \
      python3 signals/predict.py

  Or use continuous mode as a long-running service:

    ./run.sh --continuous --interval 60 --quiet &

  Exit codes:
    0  All files validated successfully
    1  One or more files had parse/validation errors
    2  Configuration or build error
═══════════════════════════════════════════════════════════════
EOF
    exit 0
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --continuous)    CONTINUOUS=true;     shift ;;
        --interval)      INTERVAL="$2";       shift 2 ;;
        --max-runs)      MAX_RUNS="$2";       shift 2 ;;
        --dirty)         DIRTY=true;          shift ;;
        --validate-only) VALIDATE_ONLY=true;  shift ;;
        --fetch-only)    FETCH_ONLY=true;     shift ;;
        --rebuild)       REBUILD=true;        shift ;;
        --test)          RUN_TESTS=true;      shift ;;
        --bench)         RUN_BENCH=true;      shift ;;
        --quiet)         QUIET=true;          shift ;;
        --help|-h)       show_help ;;
        -*)
            echo "ERROR: Unknown flag: $1"
            echo "Run ./run.sh --help for usage."
            exit 2
            ;;
        *)
            TICKERS="${TICKERS:+$TICKERS }$1"
            shift
            ;;
    esac
done

# Default tickers if none specified
TICKERS="${TICKERS:-AAPL MSFT GOOGL AMZN META TSLA NVDA JPM V JNJ}"

if $DIRTY; then
    EXTRA_VALIDATE_ARGS="--dirty"
fi

# ── Logging ──────────────────────────────────────────────────────────────────
banner() {
    if ! $QUIET; then
        echo "$@"
    fi
}

log() {
    echo "[$(date '+%Y-%m-%d %H:%M:%S')] $*"
}

# ── Build ────────────────────────────────────────────────────────────────────
ensure_build() {
    if $REBUILD || [ ! -f build/ohlcv_pipeline ]; then
        log "Building C++ pipeline..."
        cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON 2>&1 | \
            { $QUIET && cat > /dev/null || cat; }
        cmake --build build --parallel "$(nproc)" 2>&1 | \
            { $QUIET && cat > /dev/null || cat; }
        REBUILD=false  # only rebuild once
        log "Build complete."
    fi
}

# ── Test / Bench shortcuts ───────────────────────────────────────────────────
if $RUN_TESTS; then
    ensure_build
    log "Running tests..."
    cd build && ctest --output-on-failure
    exit $?
fi

if $RUN_BENCH; then
    ensure_build
    log "Running benchmarks..."
    ./build/ohlcv_bench
    exit $?
fi

# ── Single Pipeline Run ─────────────────────────────────────────────────────
run_pipeline() {
    local run_num="${1:-1}"

    banner ""
    banner "═══════════════════════════════════════════════════════════════"
    banner "  OHLCV Pipeline — Run #${run_num}"
    banner "═══════════════════════════════════════════════════════════════"

    # Step 1: Fetch
    if ! $VALIDATE_ONLY; then
        log "[1/3] Fetching market data for: ${TICKERS}"
        python3 data/raw/fetcher.py --tickers $TICKERS
    else
        log "[1/3] Fetch skipped (--validate-only)"
    fi

    # Step 2: Build (if needed)
    if ! $FETCH_ONLY; then
        ensure_build
        log "[2/3] Build ready."

        # Step 3: Validate
        log "[3/3] Running validation..."
        ./build/ohlcv_pipeline $EXTRA_VALIDATE_ARGS
        local exit_code=$?

        banner "═══════════════════════════════════════════════════════════════"
        if [ $exit_code -eq 0 ]; then
            log "Run #${run_num} complete — all files validated successfully."
        else
            log "Run #${run_num} complete — some files had errors (exit=$exit_code)."
        fi
        banner "═══════════════════════════════════════════════════════════════"

        return $exit_code
    else
        log "[2/3] Validation skipped (--fetch-only)"
        log "[3/3] Fetch-only run #${run_num} complete."
        return 0
    fi
}

# ── Execution Mode ───────────────────────────────────────────────────────────
if $CONTINUOUS; then
    banner ""
    banner "═══════════════════════════════════════════════════════════════"
    banner "  OHLCV Pipeline — Continuous Mode"
    banner "  Interval: ${INTERVAL}s | Max runs: $([ $MAX_RUNS -eq 0 ] && echo '∞' || echo $MAX_RUNS)"
    banner "  Tickers:  ${TICKERS}"
    banner "  Press Ctrl+C to stop"
    banner "═══════════════════════════════════════════════════════════════"

    trap 'log "Interrupted. Shutting down gracefully."; exit 0' INT TERM

    run_count=0
    while true; do
        run_count=$((run_count + 1))

        run_pipeline "$run_count" || true  # don't exit loop on validation errors

        if [ "$MAX_RUNS" -gt 0 ] && [ "$run_count" -ge "$MAX_RUNS" ]; then
            log "Reached max runs ($MAX_RUNS). Exiting."
            break
        fi

        log "Sleeping ${INTERVAL}s until next run..."
        sleep "$INTERVAL"
    done
else
    # One-shot mode
    run_pipeline 1
    exit $?
fi