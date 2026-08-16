#include "reporter.hpp"
#include "constants.hpp"

#include <fstream>
#include <sstream>
#include <iostream>
#include <iomanip>
#include <chrono>
#include <cstdlib>
#include <array>
#include <cstdio>

namespace ohlcv {

// ── Helpers ─────────────────────────────────────────────────────────────────

namespace {

/// Escape a string for JSON output (minimal — handles quotes, backslashes, newlines).
std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:   out += c;      break;
        }
    }
    return out;
}

/// Run a shell command and return its stdout (trimmed).
std::string exec_command(const std::string& cmd) {
    std::array<char, 256> buffer;
    std::string result;
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return "";
    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        result += buffer.data();
    }
    pclose(pipe);
    // Trim trailing whitespace
    while (!result.empty() && (result.back() == '\n' || result.back() == '\r' || result.back() == ' '))
        result.pop_back();
    return result;
}

}  // anonymous namespace

// ── Git commit SHA ──────────────────────────────────────────────────────────

std::string get_git_commit_sha() {
    std::string sha = exec_command("git rev-parse HEAD 2>/dev/null");
    return sha.empty() ? "unknown" : sha;
}

// ── UTC Timestamp ───────────────────────────────────────────────────────────

std::string get_utc_timestamp() {
    auto now = std::chrono::system_clock::now();
    auto time_t_now = std::chrono::system_clock::to_time_t(now);
    std::tm tm_utc{};
    gmtime_r(&time_t_now, &tm_utc);

    std::ostringstream oss;
    oss << std::put_time(&tm_utc, "%Y-%m-%dT%H:%M:%SZ");
    return oss.str();
}

// ── Write Validated CSV ─────────────────────────────────────────────────────

void write_validated_csv(const ValidationOutput& output,
                         const std::filesystem::path& outdir) {
    std::filesystem::create_directories(outdir);
    auto path = outdir / (output.symbol + "_validated.csv");

    std::ofstream file(path);
    if (!file.is_open()) {
        std::cerr << "ERROR: Cannot write validated CSV: " << path << "\n";
        return;
    }

    file << "timestamp,open,high,low,close,volume\n";
    file << std::fixed << std::setprecision(4);

    for (const auto& bar : output.clean_bars) {
        file << bar.timestamp << ","
             << bar.open.to_double() << ","
             << bar.high.to_double() << ","
             << bar.low.to_double() << ","
             << bar.close.to_double() << ","
             << bar.volume << "\n";
    }

    file.close();
}

// ── Write Quarantine CSV ────────────────────────────────────────────────────

void write_quarantine_csv(const ValidationOutput& output,
                          const std::vector<BarValidation>& validations,
                          const std::filesystem::path& outdir) {
    std::filesystem::create_directories(outdir);
    auto path = outdir / (output.symbol + "_quarantine.csv");

    std::ofstream file(path);
    if (!file.is_open()) {
        std::cerr << "ERROR: Cannot write quarantine CSV: " << path << "\n";
        return;
    }

    file << "source_row,timestamp,open,high,low,close,volume,rule_ids,reasons\n";
    file << std::fixed << std::setprecision(4);

    // Build a map of quarantined bars by source_row for quick lookup
    for (const auto& bv : validations) {
        if (!bv.quarantined) continue;

        // Find the corresponding bar in quarantined_bars
        const OHLCVBar* bar_ptr = nullptr;
        for (const auto& qbar : output.quarantined_bars) {
            if (qbar.source_row == bv.source_row) {
                bar_ptr = &qbar;
                break;
            }
        }
        if (!bar_ptr) continue;
        const auto& bar = *bar_ptr;

        // Collect rule IDs and reasons
        std::string rule_ids, reasons;
        for (const auto& v : bv.violations) {
            if (v.severity == Severity::HARD) {
                if (!rule_ids.empty()) rule_ids += "|";
                rule_ids += v.rule_id;
                if (!reasons.empty()) reasons += "|";
                reasons += v.reason;
            }
        }

        file << bar.source_row << ","
             << bar.timestamp << ","
             << bar.open.to_double() << ","
             << bar.high.to_double() << ","
             << bar.low.to_double() << ","
             << bar.close.to_double() << ","
             << bar.volume << ","
             << "\"" << rule_ids << "\","
             << "\"" << reasons << "\"\n";
    }

    file.close();
}

// ── Write Manifest ──────────────────────────────────────────────────────────

void write_manifest(const RunManifest& manifest,
                    const std::filesystem::path& outpath) {
    std::filesystem::create_directories(outpath.parent_path());

    std::ofstream file(outpath);
    if (!file.is_open()) {
        std::cerr << "ERROR: Cannot write manifest: " << outpath << "\n";
        return;
    }

    file << "{\n";
    file << "  \"run_timestamp\": \"" << json_escape(manifest.run_timestamp) << "\",\n";
    file << "  \"ruleset_version\": \"" << json_escape(manifest.ruleset_version) << "\",\n";
    file << "  \"pipeline_version\": \"" << json_escape(manifest.pipeline_version) << "\",\n";
    file << "  \"git_commit_sha\": \"" << json_escape(manifest.git_commit_sha) << "\",\n";
    file << "  \"entries\": [\n";

    for (size_t i = 0; i < manifest.entries.size(); ++i) {
        const auto& e = manifest.entries[i];
        file << "    {\n";
        file << "      \"symbol\": \"" << json_escape(e.symbol) << "\",\n";
        file << "      \"input_file_hash\": \"" << json_escape(e.input_file_hash) << "\",\n";
        file << "      \"total_bars\": " << e.total_bars << ",\n";
        file << "      \"clean_bars\": " << e.clean_bars << ",\n";
        file << "      \"quarantined_bars\": " << e.quarantined_bars << ",\n";
        file << "      \"flagged_bars\": " << e.flagged_bars << ",\n";
        file << "      \"violations_per_rule\": {\n";

        size_t j = 0;
        for (const auto& [rule_id, count] : e.violations_per_rule) {
            file << "        \"" << json_escape(rule_id) << "\": " << count;
            if (++j < e.violations_per_rule.size()) file << ",";
            file << "\n";
        }

        file << "      }\n";
        file << "    }";
        if (i + 1 < manifest.entries.size()) file << ",";
        file << "\n";
    }

    file << "  ]\n";
    file << "}\n";

    file.close();
}

// ── Print Summary ───────────────────────────────────────────────────────────

void print_summary(const RunManifest& manifest) {
    std::cout << "\n";
    std::cout << "══════════════════════════════════════════════════════════════\n";
    std::cout << "  OHLCV Pipeline — Validation Report\n";
    std::cout << "══════════════════════════════════════════════════════════════\n";
    std::cout << "  Run:      " << manifest.run_timestamp << "\n";
    std::cout << "  Ruleset:  " << manifest.ruleset_version << "\n";
    std::cout << "  Pipeline: " << manifest.pipeline_version << "\n";
    std::cout << "  Commit:   " << manifest.git_commit_sha << "\n";
    std::cout << "──────────────────────────────────────────────────────────────\n";

    size_t total_all = 0, clean_all = 0, quar_all = 0, flag_all = 0;

    for (const auto& e : manifest.entries) {
        std::cout << "\n  " << e.symbol << ":\n";
        std::cout << "    Total:       " << e.total_bars << " bars\n";
        std::cout << "    Clean:       " << e.clean_bars << "\n";
        std::cout << "    Quarantined: " << e.quarantined_bars << "\n";
        std::cout << "    Flagged:     " << e.flagged_bars << "\n";

        if (!e.violations_per_rule.empty()) {
            std::cout << "    Violations:\n";
            for (const auto& [rule_id, count] : e.violations_per_rule) {
                std::cout << "      " << rule_id << ": " << count << "\n";
            }
        }

        total_all += e.total_bars;
        clean_all += e.clean_bars;
        quar_all  += e.quarantined_bars;
        flag_all  += e.flagged_bars;
    }

    std::cout << "\n──────────────────────────────────────────────────────────────\n";
    std::cout << "  TOTALS:  " << total_all << " bars | "
              << clean_all << " clean | "
              << quar_all << " quarantined | "
              << flag_all << " flagged\n";
    std::cout << "══════════════════════════════════════════════════════════════\n\n";
}

}  // namespace ohlcv
