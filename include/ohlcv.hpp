#ifndef OHLCV_HPP
#define OHLCV_HPP

#include <cstdint>
#include <string>
#include <vector>

struct OHLCV {
    float open;
    float high;
    float low;
    float close;
    int64_t volume;
    int64_t timestamp;
};

struct TickerData {
    std::string ticker_id;
    std::vector<OHLCV> ohlcvs;
};

#endif  // OHLCV_HPP