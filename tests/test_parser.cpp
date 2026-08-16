#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include "parser.hpp"
#include "types.hpp"

#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

// ── Helper: path to test fixtures ───────────────────────────────────────────
static fs::path fixture(const std::string& name) {
    // Look relative to the binary, then relative to project root
    for (const auto& base : {fs::path("tests/fixtures"),
                              fs::path("../tests/fixtures"),
                              fs::path("../../tests/fixtures")}) {
        auto p = base / name;
        if (fs::exists(p)) return p;
    }
    return fs::path("tests/fixtures") / name;
}

// ═══════════════════════════════════════════════════════════════════════════
//  GOOD CASE: Valid CSV parses correctly
// ═══════════════════════════════════════════════════════════════════════════

TEST_CASE("Parser: valid CSV parses all rows correctly") {
    auto result = ohlcv::parse_csv(fixture("TEST_clean.csv"));

    REQUIRE(result.success);
    CHECK(result.error.empty());
    REQUIRE(result.data.bars.size() == 10);
    CHECK(result.data.symbol == "TEST");

    // Verify first bar
    const auto& bar0 = result.data.bars[0];
    CHECK(bar0.timestamp == 1700000000);
    CHECK(bar0.open  == FixedPrice::from_double(150.0));
    CHECK(bar0.high  == FixedPrice::from_double(152.5));
    CHECK(bar0.low   == FixedPrice::from_double(149.0));
    CHECK(bar0.close == FixedPrice::from_double(151.0));
    CHECK(bar0.volume == 1000000);
    CHECK(bar0.source_row == 2);  // row 1 = header, row 2 = first data
}

TEST_CASE("Parser: SHA-256 hash is computed") {
    auto result = ohlcv::parse_csv(fixture("TEST_clean.csv"));
    REQUIRE(result.success);
    CHECK(result.file_sha256.size() == 64);  // hex digest length
}

TEST_CASE("Parser: symbol extracted from filename") {
    auto result = ohlcv::parse_csv(fixture("TEST_clean.csv"));
    REQUIRE(result.success);
    CHECK(result.data.symbol == "TEST");
}

TEST_CASE("Parser: FixedPrice conversion roundtrip") {
    auto fp = FixedPrice::from_double(123.4567);
    CHECK(fp.to_double() == doctest::Approx(123.4567).epsilon(0.0001));
    CHECK(fp.is_positive());
    CHECK_FALSE(fp.is_zero());
}

// ═══════════════════════════════════════════════════════════════════════════
//  BAD CASE: Missing columns
// ═══════════════════════════════════════════════════════════════════════════

TEST_CASE("Parser: missing columns are rejected") {
    auto result = ohlcv::parse_csv(fixture("TEST_missing_cols.csv"));
    CHECK_FALSE(result.success);
    CHECK(result.error.find("Missing required columns") != std::string::npos);
}

TEST_CASE("Parser: non-existent file") {
    auto result = ohlcv::parse_csv("nonexistent_file_12345.csv");
    CHECK_FALSE(result.success);
    CHECK(result.error.find("Cannot open file") != std::string::npos);
}

// ═══════════════════════════════════════════════════════════════════════════
//  BOUNDARY: Edge cases
// ═══════════════════════════════════════════════════════════════════════════

TEST_CASE("Parser: boundary case — single row, high==low, zero volume") {
    auto result = ohlcv::parse_csv(fixture("TEST_boundary.csv"));
    REQUIRE(result.success);
    REQUIRE(result.data.bars.size() == 1);

    const auto& bar = result.data.bars[0];
    CHECK(bar.open == bar.high);
    CHECK(bar.high == bar.low);
    CHECK(bar.low  == bar.close);
    CHECK(bar.volume == 0);
}

TEST_CASE("Parser: dirty CSV still parses (validation is separate)") {
    auto result = ohlcv::parse_csv(fixture("TEST_dirty.csv"));
    REQUIRE(result.success);
    CHECK(result.data.bars.size() == 10);
}

// ═══════════════════════════════════════════════════════════════════════════
//  FILE DISCOVERY
// ═══════════════════════════════════════════════════════════════════════════

TEST_CASE("Parser: discover_csvs finds fixture files") {
    auto csvs = ohlcv::discover_csvs(fixture("TEST_clean.csv").parent_path());
    CHECK(csvs.size() >= 3);

    // Should be sorted deterministically
    for (size_t i = 1; i < csvs.size(); ++i) {
        CHECK(csvs[i-1] < csvs[i]);
    }
}

TEST_CASE("Parser: discover_csvs on non-existent dir returns empty") {
    auto csvs = ohlcv::discover_csvs("/tmp/nonexistent_dir_12345");
    CHECK(csvs.empty());
}

// ═══════════════════════════════════════════════════════════════════════════
//  FixedPrice arithmetic
// ═══════════════════════════════════════════════════════════════════════════

TEST_CASE("FixedPrice: comparison operators") {
    auto a = FixedPrice::from_double(100.0);
    auto b = FixedPrice::from_double(200.0);

    CHECK(a < b);
    CHECK(a <= b);
    CHECK(b > a);
    CHECK(b >= a);
    CHECK(a != b);
    CHECK(a == a);
}

TEST_CASE("FixedPrice: arithmetic") {
    auto a = FixedPrice::from_double(100.0);
    auto b = FixedPrice::from_double(50.0);

    auto sum  = a + b;
    auto diff = a - b;

    CHECK(sum.to_double()  == doctest::Approx(150.0));
    CHECK(diff.to_double() == doctest::Approx(50.0));
}

TEST_CASE("FixedPrice: zero and negative") {
    auto zero = FixedPrice::from_double(0.0);
    auto neg  = FixedPrice::from_double(-10.0);

    CHECK(zero.is_zero());
    CHECK_FALSE(zero.is_positive());
    CHECK_FALSE(neg.is_positive());
    CHECK_FALSE(neg.is_zero());
}
