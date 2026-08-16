#pragma once
#ifndef REPORTER_HPP
#define REPORTER_HPP

#include <string>
#include <vector>
#include <filesystem>
#include <map>
#include "ohlcv.hpp"

namespace ohlcv {

// ── Run Manifest ────────────────────────────────────────────────────────────

struct ManifestEntry {
    std::string symbol;
    std::string input_file_hash;
    size_t      total_bars       = 0;
    size_t      clean_bars       = 0;
    size_t      quarantined_bars = 0;
    size_t      flagged_bars     = 0;    // SOFT violations (passed but flagged)
    std::map<std::string, size_t> violations_per_rule;
};

struct RunManifest {
    std::string              run_timestamp;       // ISO 8601 UTC
    std::string              ruleset_version;
    std::string              pipeline_version;
    std::string              git_commit_sha;
    std::vector<ManifestEntry> entries;
};

// ── Reporter ────────────────────────────────────────────────────────────────

/// Write validated (clean) bars to CSV.
void write_validated_csv(const ValidationOutput& output,
                         const std::filesystem::path& outdir);

/// Write quarantined bars to CSV with violation reason codes.
void write_quarantine_csv(const ValidationOutput& output,
                          const std::vector<BarValidation>& validations,
                          const std::filesystem::path& outdir);

/// Write the run manifest as JSON.
void write_manifest(const RunManifest& manifest,
                    const std::filesystem::path& outpath);

/// Print a human-readable summary to stdout.
void print_summary(const RunManifest& manifest);

/// Get the current git commit SHA (or "unknown" if not in a git repo).
std::string get_git_commit_sha();

/// Get the current UTC timestamp in ISO 8601 format.
std::string get_utc_timestamp();

}  // namespace ohlcv

#endif  // REPORTER_HPP
