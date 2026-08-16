#pragma once
#ifndef PARSER_HPP
#define PARSER_HPP

#include <string>
#include <vector>
#include <filesystem>
#include "ohlcv.hpp"

namespace ohlcv {

/// Result of parsing a single CSV file.
struct ParseResult {
    bool        success = false;
    std::string error;            // non-empty on failure
    TickerData  data;
    std::string file_sha256;      // SHA-256 hex digest of the input file
};

/// Parse a single OHLCV CSV file.
/// Expected columns: timestamp, open, high, low, close, volume
/// The ticker symbol is extracted from the filename (e.g. "AAPL_clean.csv" → "AAPL").
ParseResult parse_csv(const std::filesystem::path& filepath,
                      const std::string& venue = "YAHOO");

/// Discover all CSV files in a directory.
std::vector<std::filesystem::path> discover_csvs(const std::filesystem::path& dir);

/// Compute SHA-256 hex digest of a file's contents (for manifest).
std::string sha256_file(const std::filesystem::path& filepath);

}  // namespace ohlcv

#endif  // PARSER_HPP
