#!/usr/bin/env python3
"""
fetch_data.py — Top-level convenience wrapper.
Delegates to data/raw/fetcher.py with all CLI arguments forwarded.

Usage:
    python3 fetch_data.py --tickers AAPL MSFT GOOGL
    python3 fetch_data.py --years 3
"""

import sys
import os
import importlib.util

def main():
    fetcher_path = os.path.join(os.path.dirname(__file__), "data", "raw", "fetcher.py")
    if not os.path.exists(fetcher_path):
        print(f"ERROR: Fetcher not found at {fetcher_path}")
        sys.exit(1)

    spec = importlib.util.spec_from_file_location("fetcher", fetcher_path)
    fetcher = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(fetcher)

if __name__ == "__main__":
    main()
