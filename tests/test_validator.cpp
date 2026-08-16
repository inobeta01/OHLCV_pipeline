#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include "validator.hpp"
#include "types.hpp"

static OHLCVBar make_bar(int64_t ts, double o, double h, double l, double c,
                         int64_t vol, size_t row = 0) {
    OHLCVBar bar;
    bar.timestamp  = ts;
    bar.open       = FixedPrice::from_double(o);
    bar.high       = FixedPrice::from_double(h);
    bar.low        = FixedPrice::from_double(l);
    bar.close      = FixedPrice::from_double(c);
    bar.volume     = vol;
    bar.source_row = row;
    return bar;
}

static TickerData make_valid_series(int n, int64_t base_ts = 1700000000) {
    TickerData td;
    td.symbol = "TEST"; td.venue = "YAHOO";
    for (int i = 0; i < n; ++i) {
        double p = 100.0 + i;
        td.bars.push_back(make_bar(base_ts + i * 86400,
            p, p + 2.0, p - 1.0, p + 1.0, 1000000 + i * 10000, (size_t)(i + 2)));
    }
    return td;
}

// ── Rule Registry ──
TEST_CASE("rule registry: 6 HARD + 4 SOFT") {
    const auto& r = ohlcv::get_rule_registry();
    CHECK(r.size() == 10);
    int h=0,s=0;
    for(auto& x:r){if(x.severity==Severity::HARD)h++;else s++;}
    CHECK(h==6); CHECK(s==4);
}

// ── OHLC Consistency ──
TEST_CASE("OHLC: good") {
    TickerData td; td.symbol="T"; td.venue="Y";
    td.bars.push_back(make_bar(1700000000,150,155,148,152,1000000,2));
    auto o = ohlcv::validate(td);
    CHECK(o.clean_bars.size()==1); CHECK(o.quarantined_bars.empty());
}
TEST_CASE("OHLC: bad low>high") {
    TickerData td; td.symbol="T"; td.venue="Y";
    td.bars.push_back(make_bar(1700000000,150,140,160,152,1000000,2));
    auto o = ohlcv::validate(td);
    CHECK(o.quarantined_bars.size()==1);
}
TEST_CASE("OHLC: boundary high==low (doji)") {
    TickerData td; td.symbol="T"; td.venue="Y";
    td.bars.push_back(make_bar(1700000000,100,100,100,100,500000,2));
    auto o = ohlcv::validate(td);
    CHECK(o.clean_bars.size()==1);
}

// ── Price Positive ──
TEST_CASE("PRICE_POSITIVE: good") {
    TickerData td; td.symbol="T"; td.venue="Y";
    td.bars.push_back(make_bar(1700000000,10,12,9,11,100000,2));
    CHECK(ohlcv::validate(td).clean_bars.size()==1);
}
TEST_CASE("PRICE_POSITIVE: bad zero price") {
    TickerData td; td.symbol="T"; td.venue="Y";
    td.bars.push_back(make_bar(1700000000,0,0,0,0,100000,2));
    CHECK(ohlcv::validate(td).quarantined_bars.size()==1);
}
TEST_CASE("PRICE_POSITIVE: negative allowed when whitelisted") {
    TickerData td; td.symbol="CL"; td.venue="CME";
    td.bars.push_back(make_bar(1700000000,-5,-3,-8,-4,50000,2));
    ohlcv::ValidatorConfig cfg; cfg.allow_negative_prices=true;
    auto o = ohlcv::validate(td,cfg);
    bool pv=false;
    for(auto&v:o.validations[0].violations) if(v.rule_id==ohlcv::rule::PRICE_POSITIVE)pv=true;
    CHECK_FALSE(pv);
}

// ── Volume Non-Negative ──
TEST_CASE("VOLUME: good") {
    TickerData td; td.symbol="T"; td.venue="Y";
    td.bars.push_back(make_bar(1700000000,100,105,98,102,500000,2));
    CHECK(ohlcv::validate(td).clean_bars.size()==1);
}
TEST_CASE("VOLUME: bad negative") {
    TickerData td; td.symbol="T"; td.venue="Y";
    td.bars.push_back(make_bar(1700000000,100,105,98,102,-999,2));
    CHECK(ohlcv::validate(td).quarantined_bars.size()==1);
}
TEST_CASE("VOLUME: boundary zero (SOFT flag)") {
    TickerData td; td.symbol="T"; td.venue="Y";
    td.bars.push_back(make_bar(1700000000,100,105,98,102,0,2));
    auto o = ohlcv::validate(td);
    CHECK(o.clean_bars.size()==1);
    bool f=false;
    for(auto&v:o.validations[0].violations)if(v.rule_id==ohlcv::rule::ZERO_VOLUME_FLAG)f=true;
    CHECK(f);
}

// ── Timestamp Alignment ──
TEST_CASE("TS_ALIGN: good daily") {
    auto o = ohlcv::validate(make_valid_series(5));
    CHECK(o.quarantined_bars.empty());
}
TEST_CASE("TS_ALIGN: bad 10-day gap") {
    TickerData td; td.symbol="T"; td.venue="Y";
    td.bars.push_back(make_bar(1700000000,100,105,98,102,500000,2));
    td.bars.push_back(make_bar(1700864000,103,107,101,105,600000,3));
    auto o = ohlcv::validate(td);
    bool f=false;
    for(auto&bv:o.validations)for(auto&v:bv.violations)if(v.rule_id==ohlcv::rule::TIMESTAMP_ALIGNMENT)f=true;
    CHECK(f);
}
TEST_CASE("TS_ALIGN: boundary weekend gap ok") {
    TickerData td; td.symbol="T"; td.venue="Y";
    td.bars.push_back(make_bar(1700000000,100,105,98,102,500000,2));
    td.bars.push_back(make_bar(1700259200,103,107,101,105,600000,3));
    auto o = ohlcv::validate(td);
    bool f=false;
    for(auto&bv:o.validations)for(auto&v:bv.violations)if(v.rule_id==ohlcv::rule::TIMESTAMP_ALIGNMENT)f=true;
    CHECK_FALSE(f);
}

// ── Duplicates & Monotonic ──
TEST_CASE("DUPLICATES: bad") {
    TickerData td; td.symbol="T"; td.venue="Y";
    td.bars.push_back(make_bar(1700000000,100,105,98,102,500000,2));
    td.bars.push_back(make_bar(1700000000,101,106,99,103,600000,3));
    CHECK(ohlcv::validate(td).quarantined_bars.size()==2);
}
TEST_CASE("MONOTONIC: bad") {
    TickerData td; td.symbol="T"; td.venue="Y";
    td.bars.push_back(make_bar(1700086400,100,105,98,102,500000,2));
    td.bars.push_back(make_bar(1700000000,101,106,99,103,600000,3));
    bool f=false;
    auto o=ohlcv::validate(td);
    for(auto&bv:o.validations)for(auto&v:bv.violations)if(v.rule_id==ohlcv::rule::MONOTONIC_TIMESTAMPS)f=true;
    CHECK(f);
}

// ── Stale Price ──
TEST_CASE("STALE: good varying prices") {
    auto o = ohlcv::validate(make_valid_series(10));
    bool f=false;
    for(auto&bv:o.validations)for(auto&v:bv.violations)if(v.rule_id==ohlcv::rule::STALE_PRICE)f=true;
    CHECK_FALSE(f);
}
TEST_CASE("STALE: bad 5 identical OHLC") {
    TickerData td; td.symbol="T"; td.venue="Y";
    for(int i=0;i<5;i++)
        td.bars.push_back(make_bar(1700000000+i*86400,100,105,98,102,500000+i*1000,(size_t)(i+2)));
    bool f=false;
    auto o=ohlcv::validate(td);
    for(auto&bv:o.validations)for(auto&v:bv.violations)if(v.rule_id==ohlcv::rule::STALE_PRICE)f=true;
    CHECK(f);
}

// ── Multi-violation & edge cases ──
TEST_CASE("Multi-violation: quarantined once") {
    TickerData td; td.symbol="T"; td.venue="Y";
    td.bars.push_back(make_bar(1700000000,100,90,110,95,-100,2));
    auto o = ohlcv::validate(td);
    CHECK(o.quarantined_bars.size()==1);
    CHECK(o.validations[0].violations.size()>=2);
}
TEST_CASE("Empty input") {
    TickerData td; td.symbol="E"; td.venue="Y";
    auto o = ohlcv::validate(td);
    CHECK(o.clean_bars.empty()); CHECK(o.quarantined_bars.empty());
}
TEST_CASE("Clean series all pass") {
    auto o = ohlcv::validate(make_valid_series(20));
    CHECK(o.clean_bars.size()==20); CHECK(o.quarantined_bars.empty());
}
