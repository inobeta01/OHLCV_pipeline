// ── OHLCV Pipeline — Main Entry Point ────────────────────────────────────────
// Ingests CSV files from data/raw/, validates against the rule engine,
// writes clean data to data/validated/, quarantined rows to data/quarantine/,
// and a run manifest to data/manifest.json.
//
// Usage:
//   ./ohlcv_pipeline                          # defaults: data/raw/ → data/validated/
//   ./ohlcv_pipeline --input path/to/csvs     # custom input dir
//   ./ohlcv_pipeline --dirty                  # validate dirty CSVs instead

#include <iostream>
#include <string>
#include <filesystem>
#include <cstring>

#include "parser.hpp"
#include "validator.hpp"
#include "reporter.hpp"
#include "constants.hpp"

namespace fs = std::filesystem;

struct PipelineArgs {
    fs::path input_dir    = "data/raw";
    fs::path output_dir   = "data/validated";
    fs::path quarantine_dir = "data/quarantine";
    fs::path manifest_path  = "data/manifest.json";
    bool     dirty_mode   = false;  // if true, read from data/raw/dirty/
};

static PipelineArgs parse_args(int argc, char* argv[]) {
    PipelineArgs args;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            args.input_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--output") == 0 && i + 1 < argc) {
            args.output_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--quarantine") == 0 && i + 1 < argc) {
            args.quarantine_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--manifest") == 0 && i + 1 < argc) {
            args.manifest_path = argv[++i];
        } else if (std::strcmp(argv[i], "--dirty") == 0) {
            args.dirty_mode = true;
        } else if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            std::cout << "Usage: ohlcv_pipeline [OPTIONS]\n"
                      << "\nOptions:\n"
                      << "  --input DIR        Input CSV directory  (default: data/raw)\n"
                      << "  --output DIR       Validated output dir (default: data/validated)\n"
                      << "  --quarantine DIR   Quarantine output dir (default: data/quarantine)\n"
                      << "  --manifest FILE    Manifest output path (default: data/manifest.json)\n"
                      << "  --dirty            Read from data/raw/dirty/ instead\n"
                      << "  -h, --help         Show this help\n";
            std::exit(0);
        }
    }

    if (args.dirty_mode) {
        args.input_dir = "data/raw/dirty";
    }

    return args;
}

int main(int argc, char* argv[]) {
    auto args = parse_args(argc, argv);

    std::cout << "\n══════════════════════════════════════════════════════════════\n";
    std::cout << "  OHLCV Pipeline v" << ohlcv::PIPELINE_VERSION << "\n";
    std::cout << "══════════════════════════════════════════════════════════════\n";
    std::cout << "  Input:      " << args.input_dir << "\n";
    std::cout << "  Output:     " << args.output_dir << "\n";
    std::cout << "  Quarantine: " << args.quarantine_dir << "\n";
    std::cout << "  Manifest:   " << args.manifest_path << "\n";
    std::cout << "──────────────────────────────────────────────────────────────\n";

    // ── Discover CSVs ───────────────────────────────────────────────────────
    auto csvs = ohlcv::discover_csvs(args.input_dir);
    if (csvs.empty()) {
        std::cerr << "\n  ERROR: No CSV files found in " << args.input_dir << "\n";
        std::cerr << "  Run the data fetcher first:\n";
        std::cerr << "    python3 data/raw/fetcher.py --tickers AAPL MSFT\n\n";
        return 1;
    }

    std::cout << "  Found " << csvs.size() << " CSV file(s)\n\n";

    // ── Prepare manifest ────────────────────────────────────────────────────
    ohlcv::RunManifest manifest;
    manifest.run_timestamp    = ohlcv::get_utc_timestamp();
    manifest.ruleset_version  = ohlcv::RULESET_VERSION;
    manifest.pipeline_version = ohlcv::PIPELINE_VERSION;
    manifest.git_commit_sha   = ohlcv::get_git_commit_sha();

    ohlcv::ValidatorConfig config;  // default thresholds

    int success_count = 0;
    int error_count   = 0;

    for (const auto& csv_path : csvs) {
        std::cout << "  Processing: " << csv_path.filename() << "\n";

        // ── Parse ───────────────────────────────────────────────────────────
        auto parse_result = ohlcv::parse_csv(csv_path);
        if (!parse_result.success) {
            std::cerr << "    PARSE ERROR: " << parse_result.error << "\n";
            ++error_count;
            continue;
        }

        std::cout << "    Parsed " << parse_result.data.bars.size() << " bars\n";

        // ── Validate ────────────────────────────────────────────────────────
        auto output = ohlcv::validate(parse_result.data, config);

        std::cout << "    Clean: " << output.clean_bars.size()
                  << "  Quarantined: " << output.quarantined_bars.size() << "\n";

        // ── Write outputs ───────────────────────────────────────────────────
        ohlcv::write_validated_csv(output, args.output_dir);
        ohlcv::write_quarantine_csv(output, output.validations, args.quarantine_dir);

        // ── Build manifest entry ────────────────────────────────────────────
        ohlcv::ManifestEntry entry;
        entry.symbol          = output.symbol;
        entry.input_file_hash = parse_result.file_sha256;
        entry.total_bars      = parse_result.data.bars.size();
        entry.clean_bars      = output.clean_bars.size();
        entry.quarantined_bars = output.quarantined_bars.size();

        // Count flagged (SOFT violations on clean bars) and violations per rule
        for (const auto& bv : output.validations) {
            bool has_soft = false;
            for (const auto& v : bv.violations) {
                entry.violations_per_rule[v.rule_id]++;
                if (v.severity == Severity::SOFT) has_soft = true;
            }
            if (has_soft && !bv.quarantined) entry.flagged_bars++;
        }

        manifest.entries.push_back(entry);
        ++success_count;
    }

    // ── Write manifest & summary ────────────────────────────────────────────
    ohlcv::write_manifest(manifest, args.manifest_path);
    ohlcv::print_summary(manifest);

    std::cout << "  Manifest written to: " << args.manifest_path << "\n\n";

    if (error_count > 0) {
        std::cerr << "  WARNING: " << error_count << " file(s) had parse errors.\n\n";
    }

    return (error_count > 0) ? 1 : 0;
}
