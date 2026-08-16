#include "parser.hpp"
#include "types.hpp"

#include <fstream>
#include <sstream>
#include <algorithm>
#include <stdexcept>
#include <iomanip>
#include <array>
#include <cstring>

namespace ohlcv {

// ── SHA-256 (minimal standalone implementation — no OpenSSL dependency) ──────
// Based on RFC 6234.  We keep this self-contained so the pipeline compiles
// without any external crypto library.

namespace {

static constexpr uint32_t K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
inline uint32_t ch(uint32_t x, uint32_t y, uint32_t z) { return (x & y) ^ (~x & z); }
inline uint32_t maj(uint32_t x, uint32_t y, uint32_t z) { return (x & y) ^ (x & z) ^ (y & z); }
inline uint32_t ep0(uint32_t x) { return rotr(x,2) ^ rotr(x,13) ^ rotr(x,22); }
inline uint32_t ep1(uint32_t x) { return rotr(x,6) ^ rotr(x,11) ^ rotr(x,25); }
inline uint32_t sig0(uint32_t x) { return rotr(x,7) ^ rotr(x,18) ^ (x >> 3); }
inline uint32_t sig1(uint32_t x) { return rotr(x,17) ^ rotr(x,19) ^ (x >> 10); }

std::string sha256_bytes(const std::vector<uint8_t>& data) {
    uint32_t h0 = 0x6a09e667, h1 = 0xbb67ae85, h2 = 0x3c6ef372, h3 = 0xa54ff53a;
    uint32_t h4 = 0x510e527f, h5 = 0x9b05688c, h6 = 0x1f83d9ab, h7 = 0x5be0cd19;

    uint64_t bit_len = data.size() * 8;

    // Padding
    std::vector<uint8_t> msg = data;
    msg.push_back(0x80);
    while ((msg.size() % 64) != 56) msg.push_back(0x00);
    for (int i = 7; i >= 0; --i)
        msg.push_back(static_cast<uint8_t>((bit_len >> (i * 8)) & 0xFF));

    // Process 512-bit blocks
    for (size_t offset = 0; offset < msg.size(); offset += 64) {
        uint32_t w[64];
        for (size_t i = 0; i < 16; ++i)
            w[i] = (uint32_t(msg[offset+i*4]) << 24) | (uint32_t(msg[offset+i*4+1]) << 16) |
                    (uint32_t(msg[offset+i*4+2]) << 8) | uint32_t(msg[offset+i*4+3]);
        for (int i = 16; i < 64; ++i)
            w[i] = sig1(w[i-2]) + w[i-7] + sig0(w[i-15]) + w[i-16];

        uint32_t a=h0, b=h1, c=h2, d=h3, e=h4, f=h5, g=h6, hh=h7;
        for (int i = 0; i < 64; ++i) {
            uint32_t t1 = hh + ep1(e) + ch(e,f,g) + K[i] + w[i];
            uint32_t t2 = ep0(a) + maj(a,b,c);
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h0+=a; h1+=b; h2+=c; h3+=d; h4+=e; h5+=f; h6+=g; h7+=hh;
    }

    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (auto v : {h0,h1,h2,h3,h4,h5,h6,h7})
        oss << std::setw(8) << v;
    return oss.str();
}

}  // anonymous namespace

// ── Public SHA-256 ──────────────────────────────────────────────────────────

std::string sha256_file(const std::filesystem::path& filepath) {
    std::ifstream file(filepath, std::ios::binary);
    if (!file.is_open())
        throw std::runtime_error("Cannot open file for hashing: " + filepath.string());

    std::vector<uint8_t> data((std::istreambuf_iterator<char>(file)),
                               std::istreambuf_iterator<char>());
    return sha256_bytes(data);
}

// ── CSV Parsing ─────────────────────────────────────────────────────────────

/// Trim whitespace from both ends of a string.
static std::string trim(const std::string& s) {
    auto start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    auto end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

/// Split a CSV line into fields.
static std::vector<std::string> split_csv_line(const std::string& line) {
    std::vector<std::string> fields;
    std::stringstream ss(line);
    std::string field;
    while (std::getline(ss, field, ',')) {
        fields.push_back(trim(field));
    }
    return fields;
}

/// Extract ticker symbol from filename.
/// "AAPL_clean.csv" → "AAPL",  "MSFT_dirty.csv" → "MSFT"
static std::string extract_symbol(const std::filesystem::path& filepath) {
    std::string stem = filepath.stem().string();
    auto underscore = stem.find('_');
    if (underscore != std::string::npos)
        return stem.substr(0, underscore);
    return stem;
}

ParseResult parse_csv(const std::filesystem::path& filepath,
                      const std::string& venue) {
    ParseResult result;

    std::ifstream file(filepath);
    if (!file.is_open()) {
        result.error = "Cannot open file: " + filepath.string();
        return result;
    }

    // Compute file hash for manifest
    result.file_sha256 = sha256_file(filepath);

    // Read header
    std::string header_line;
    if (!std::getline(file, header_line)) {
        result.error = "Empty file: " + filepath.string();
        return result;
    }

    auto headers = split_csv_line(header_line);

    // Map column names to indices
    int col_timestamp = -1, col_open = -1, col_high = -1;
    int col_low = -1, col_close = -1, col_volume = -1;

    for (size_t i = 0; i < headers.size(); ++i) {
        std::string h = headers[i];
        std::transform(h.begin(), h.end(), h.begin(), ::tolower);
        if      (h == "timestamp") col_timestamp = static_cast<int>(i);
        else if (h == "open")      col_open      = static_cast<int>(i);
        else if (h == "high")      col_high      = static_cast<int>(i);
        else if (h == "low")       col_low       = static_cast<int>(i);
        else if (h == "close")     col_close     = static_cast<int>(i);
        else if (h == "volume")    col_volume    = static_cast<int>(i);
    }

    // Schema validation: all required columns must be present
    if (col_timestamp < 0 || col_open < 0 || col_high < 0 ||
        col_low < 0 || col_close < 0 || col_volume < 0) {
        result.error = "Missing required columns. Expected: timestamp, open, high, low, close, volume. "
                       "Found headers: " + header_line;
        return result;
    }

    std::string symbol = extract_symbol(filepath);
    result.data.symbol = symbol;
    result.data.venue  = venue;

    // Parse rows
    std::string line;
    size_t row_num = 1;  // 1-indexed, row 1 = first data row (after header)
    while (std::getline(file, line)) {
        ++row_num;
        if (trim(line).empty()) continue;

        auto fields = split_csv_line(line);
        size_t min_cols = static_cast<size_t>(
            std::max({col_timestamp, col_open, col_high, col_low, col_close, col_volume}) + 1);

        if (fields.size() < min_cols) {
            result.error = "Row " + std::to_string(row_num) +
                           ": insufficient columns (expected " + std::to_string(min_cols) +
                           ", got " + std::to_string(fields.size()) + ")";
            return result;
        }

        OHLCVBar bar;
        bar.source_row = row_num;

        try {
            bar.timestamp = std::stoll(fields[static_cast<size_t>(col_timestamp)]);
            bar.open      = FixedPrice::from_double(std::stod(fields[static_cast<size_t>(col_open)]));
            bar.high      = FixedPrice::from_double(std::stod(fields[static_cast<size_t>(col_high)]));
            bar.low       = FixedPrice::from_double(std::stod(fields[static_cast<size_t>(col_low)]));
            bar.close     = FixedPrice::from_double(std::stod(fields[static_cast<size_t>(col_close)]));
            bar.volume    = std::stoll(fields[static_cast<size_t>(col_volume)]);
        } catch (const std::exception& e) {
            result.error = "Row " + std::to_string(row_num) +
                           ": type conversion error — " + e.what();
            return result;
        }

        result.data.bars.push_back(bar);
    }

    if (result.data.bars.empty()) {
        result.error = "No data rows found in: " + filepath.string();
        return result;
    }

    result.success = true;
    return result;
}

// ── File discovery ──────────────────────────────────────────────────────────

std::vector<std::filesystem::path> discover_csvs(const std::filesystem::path& dir) {
    std::vector<std::filesystem::path> csvs;

    if (!std::filesystem::exists(dir) || !std::filesystem::is_directory(dir)) {
        return csvs;
    }

    for (const auto& entry : std::filesystem::directory_iterator(dir)) {
        if (entry.is_regular_file()) {
            auto ext = entry.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext == ".csv") {
                csvs.push_back(entry.path());
            }
        }
    }

    // Sort for deterministic processing order
    std::sort(csvs.begin(), csvs.end());
    return csvs;
}

}  // namespace ohlcv
