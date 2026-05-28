"""
fetch_data.py
-------------
Fetches daily OHLCV data for user-specified tickers from Yahoo Finance.
Saves clean CSVs to data/raw/ and dirty CSVs to data/raw/dirty/.

Usage:
    python fetch_data.py
    python fetch_data.py --tickers AAPL MSFT GOOGL
    python fetch_data.py --tickers AAPL MSFT --years 3
    python fetch_data.py --file tickers.txt

Bad data injected into dirty CSVs:
    1. Negative volume
    2. OHLCV constraint breach  (low > high)
    3. Timestamp gap            (missing trading day)
"""

import os
import random
import argparse
import pandas as pd
import yfinance as yf
from datetime import datetime, timedelta

# ── DEFAULTS ──────────────────────────────────────────────────────────────────

DEFAULT_TICKERS = [
    "AAPL", "MSFT", "GOOGL", "AMZN", "META",
    "TSLA", "NVDA", "JPM", "V", "JNJ"
]
DEFAULT_YEARS   = 5
OUTPUT_DIR      = "data/raw"
DIRTY_DIR       = "data/raw/dirty"

# ── ARG PARSING ───────────────────────────────────────────────────────────────

def parse_args():
    parser = argparse.ArgumentParser(
        description="Fetch OHLCV data and inject validation test cases."
    )
    group = parser.add_mutually_exclusive_group()
    group.add_argument(
        "--tickers", nargs="+", type=str.upper,
        help="Space-separated list of ticker symbols. e.g. --tickers AAPL MSFT GOOGL"
    )
    group.add_argument(
        "--file", type=str,
        help="Path to a .txt file with one ticker per line."
    )
    parser.add_argument(
        "--years", type=float, default=DEFAULT_YEARS,
        help=f"Years of history to fetch. Default: {DEFAULT_YEARS}"
    )
    parser.add_argument(
        "--no-dirty", action="store_true",
        help="Skip dirty CSV generation (clean data only)."
    )
    return parser.parse_args()


def resolve_tickers(args) -> list[str]:
    """
    Priority: --tickers > --file > interactive prompt > defaults.
    """
    if args.tickers:
        return args.tickers

    if args.file:
        if not os.path.exists(args.file):
            print(f"ERROR: File not found: {args.file}")
            exit(1)
        with open(args.file) as f:
            tickers = [line.strip().upper() for line in f if line.strip()]
        if not tickers:
            print("ERROR: Ticker file is empty.")
            exit(1)
        print(f"Loaded {len(tickers)} tickers from {args.file}")
        return tickers

    # Interactive prompt
    print("No tickers provided.")
    print(f"Press Enter to use defaults {DEFAULT_TICKERS}")
    print("Or type space-separated tickers: e.g. AAPL MSFT TSLA")
    user_input = input(">>> ").strip()

    if not user_input:
        print(f"Using defaults: {DEFAULT_TICKERS}")
        return DEFAULT_TICKERS

    tickers = [t.upper() for t in user_input.split()]
    print(f"Using: {tickers}")
    return tickers

# ── FETCH ─────────────────────────────────────────────────────────────────────

def fetch_ticker(ticker: str, start: str, end: str) -> pd.DataFrame | None:
    print(f"  Fetching {ticker}...")
    try:
        raw = yf.download(
            ticker,
            start=start,
            end=end,
            auto_adjust=True,
            progress=False
        )
    except Exception as e:
        print(f"  ERROR: {ticker} — {e}")
        return None

    if raw.empty:
        print(f"  WARNING: No data for {ticker} — check ticker symbol")
        return None

    if isinstance(raw.columns, pd.MultiIndex):
        raw.columns = raw.columns.get_level_values(0)

    df = raw[["Open", "High", "Low", "Close", "Volume"]].copy()
    df.columns = ["open", "high", "low", "close", "volume"]

    # Unix epoch seconds — matches int64_t timestamp in C++ struct
    df.index = pd.to_datetime(df.index).astype("int64") // 10**9
    df.index.name = "timestamp"
    df = df.reset_index()
    df["volume"] = df["volume"].astype("int64")
    df = df.dropna()
    return df

# ── BAD DATA INJECTION ────────────────────────────────────────────────────────

def inject_bad_data(df: pd.DataFrame) -> pd.DataFrame:
    dirty = df.copy()
    n     = len(dirty)

    if n < 30:
        print("  WARNING: Too few rows to inject bad data safely. Skipping.")
        return dirty

    indices = random.sample(range(10, n - 10), 3)
    idx_vol, idx_ohlcv, idx_gap = sorted(indices)

    # Type 1: Negative volume
    dirty.at[idx_vol, "volume"] = -999999
    print(f"    [BAD TYPE 1] Row {idx_vol:>4}: volume = -999999")

    # Type 2: OHLCV constraint breach
    h = dirty.at[idx_ohlcv, "high"]
    l = dirty.at[idx_ohlcv, "low"]
    dirty.at[idx_ohlcv, "low"]  = h + 10.0
    dirty.at[idx_ohlcv, "high"] = l - 10.0
    print(f"    [BAD TYPE 2] Row {idx_ohlcv:>4}: low > high (constraint breach)")

    # Type 3: Timestamp gap
    dirty.at[idx_gap, "timestamp"] += 3 * 86400
    print(f"    [BAD TYPE 3] Row {idx_gap:>4}: timestamp gap of +3 days injected")

    return dirty

# ── MAIN ──────────────────────────────────────────────────────────────────────

def main():
    args    = parse_args()
    tickers = resolve_tickers(args)

    end   = datetime.today().strftime("%Y-%m-%d")
    start = (datetime.today() - timedelta(days=args.years * 365)).strftime("%Y-%m-%d")

    os.makedirs(OUTPUT_DIR, exist_ok=True)
    if not args.no_dirty:
        os.makedirs(DIRTY_DIR, exist_ok=True)

    print(f"\nFetching {len(tickers)} ticker(s) | {start} → {end}\n")

    success, failed = 0, []

    for ticker in tickers:
        df = fetch_ticker(ticker, start, end)

        if df is None:
            failed.append(ticker)
            continue

        # Clean CSV
        clean_path = os.path.join(OUTPUT_DIR, f"{ticker}_clean.csv")
        df.to_csv(clean_path, index=False)
        print(f"  Saved clean  → {clean_path}  ({len(df)} rows)")

        # Dirty CSV
        if not args.no_dirty:
            dirty = inject_bad_data(df)
            dirty_path = os.path.join(DIRTY_DIR, f"{ticker}_dirty.csv")
            dirty.to_csv(dirty_path, index=False)
            print(f"  Saved dirty  → {dirty_path}\n")

        success += 1

    print("─" * 55)
    print(f"Done.  {success}/{len(tickers)} succeeded.")
    if failed:
        print(f"Failed: {failed}")
        print("Check ticker symbols — Yahoo Finance is case-insensitive")
        print("but symbols must be valid NYSE/NASDAQ tickers.")

if __name__ == "__main__":
    random.seed(42)
    main()