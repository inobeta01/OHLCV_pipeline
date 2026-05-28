#!/bin/bash
set -e  # exit immediately if any command fails

TICKERS=${@:-"AAPL MSFT GOOGL AMZN META TSLA NVDA JPM V JNJ"}

echo "═══════════════════════════════════"
echo " OHLCV Pipeline — Starting"
echo "═══════════════════════════════════"

echo "[1/2] Fetching market data..."
python3 fetch_data.py --tickers $TICKERS

echo "[2/2] Running C++ validation pipeline..."
./build/ohlcv_pipeline

echo "═══════════════════════════════════"
echo " Done."
echo "═══════════════════════════════════"