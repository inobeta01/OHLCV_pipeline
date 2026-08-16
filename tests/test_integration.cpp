#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include "parser.hpp"
#include "validator.hpp"
#include "reporter.hpp"

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

static fs::path fixture(const std::string& name) {
    for (const auto& base : {fs::path("tests/fixtures"),
                              fs::path("../tests/fixtures"),
                              fs::path("../../tests/fixtures")}) {
        auto p = base / name;
        if (fs::exists(p)) return p;
    }
    return fs::path("tests/fixtures") / name;
}

// ═══════════════════════════════════════════════════════════════════════════
//  End-to-end: clean file
// ═══════════════════════════════════════════════════════════════════════════

TEST_CASE("Integration: clean CSV produces all clean bars") {
    auto pr = ohlcv::parse_csv(fixture("TEST_clean.csv"));
    REQUIRE(pr.success);

    auto output = ohlcv::validate(pr.data);
    CHECK(output.clean_bars.size() == 10);
    CHECK(output.quarantined_bars.empty());
}

// ═══════════════════════════════════════════════════════════════════════════
//  End-to-end: dirty file catches injected errors
// ═══════════════════════════════════════════════════════════════════════════

TEST_CASE("Integration: dirty CSV quarantines bad rows") {
    auto pr = ohlcv::parse_csv(fixture("TEST_dirty.csv"));
    REQUIRE(pr.success);
    REQUIRE(pr.data.bars.size() == 10);

    auto output = ohlcv::validate(pr.data);
    // Dirty file has: low>high, negative volume, duplicates, non-monotonic, zero prices
    CHECK(output.quarantined_bars.size() >= 4);
    CHECK(output.clean_bars.size() < 10);
}

// ═══════════════════════════════════════════════════════════════════════════
//  Reporter: CSV output
// ═══════════════════════════════════════════════════════════════════════════

TEST_CASE("Integration: validated CSV is written correctly") {
    auto pr = ohlcv::parse_csv(fixture("TEST_clean.csv"));
    REQUIRE(pr.success);
    auto output = ohlcv::validate(pr.data);

    fs::path tmpdir = "tests/tmp_integration";
    fs::create_directories(tmpdir);

    ohlcv::write_validated_csv(output, tmpdir);
    auto outpath = tmpdir / "TEST_validated.csv";
    CHECK(fs::exists(outpath));

    // Re-parse the output to verify round-trip
    auto pr2 = ohlcv::parse_csv(outpath);
    REQUIRE(pr2.success);
    CHECK(pr2.data.bars.size() == output.clean_bars.size());

    fs::remove_all(tmpdir);
}

// ═══════════════════════════════════════════════════════════════════════════
//  Reporter: manifest
// ═══════════════════════════════════════════════════════════════════════════

TEST_CASE("Integration: manifest JSON is written") {
    fs::path tmpdir = "tests/tmp_integration";
    fs::create_directories(tmpdir);

    ohlcv::RunManifest manifest;
    manifest.run_timestamp = ohlcv::get_utc_timestamp();
    manifest.ruleset_version = "1.0.0";
    manifest.pipeline_version = "1.0.0";
    manifest.git_commit_sha = "test123";

    ohlcv::ManifestEntry entry;
    entry.symbol = "TEST";
    entry.input_file_hash = "abc123";
    entry.total_bars = 10;
    entry.clean_bars = 8;
    entry.quarantined_bars = 2;
    manifest.entries.push_back(entry);

    auto mpath = tmpdir / "manifest.json";
    ohlcv::write_manifest(manifest, mpath);
    CHECK(fs::exists(mpath));

    // Read and verify it contains expected fields
    std::ifstream f(mpath);
    std::string content((std::istreambuf_iterator<char>(f)),
                         std::istreambuf_iterator<char>());
    CHECK(content.find("\"symbol\": \"TEST\"") != std::string::npos);
    CHECK(content.find("\"total_bars\": 10") != std::string::npos);

    fs::remove_all(tmpdir);
}

// ═══════════════════════════════════════════════════════════════════════════
//  Determinism: same input → same output
// ═══════════════════════════════════════════════════════════════════════════

TEST_CASE("Integration: deterministic — two runs produce identical results") {
    auto pr1 = ohlcv::parse_csv(fixture("TEST_clean.csv"));
    auto pr2 = ohlcv::parse_csv(fixture("TEST_clean.csv"));
    REQUIRE(pr1.success);
    REQUIRE(pr2.success);

    auto o1 = ohlcv::validate(pr1.data);
    auto o2 = ohlcv::validate(pr2.data);

    CHECK(o1.clean_bars.size() == o2.clean_bars.size());
    CHECK(o1.quarantined_bars.size() == o2.quarantined_bars.size());

    for (size_t i = 0; i < o1.clean_bars.size(); ++i) {
        CHECK(o1.clean_bars[i].timestamp == o2.clean_bars[i].timestamp);
        CHECK(o1.clean_bars[i].open == o2.clean_bars[i].open);
        CHECK(o1.clean_bars[i].close == o2.clean_bars[i].close);
    }
}

// ═══════════════════════════════════════════════════════════════════════════
//  SHA-256 consistency
// ═══════════════════════════════════════════════════════════════════════════

TEST_CASE("Integration: SHA-256 is consistent across runs") {
    auto pr1 = ohlcv::parse_csv(fixture("TEST_clean.csv"));
    auto pr2 = ohlcv::parse_csv(fixture("TEST_clean.csv"));
    REQUIRE(pr1.success);
    REQUIRE(pr2.success);
    CHECK(pr1.file_sha256 == pr2.file_sha256);
    CHECK(pr1.file_sha256.size() == 64);
}
