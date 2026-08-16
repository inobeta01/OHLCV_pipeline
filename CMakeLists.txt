cmake_minimum_required(VERSION 3.16)
project(ohlcv_pipeline
    VERSION   1.0.0
    LANGUAGES CXX
    DESCRIPTION "OHLCV market data validation pipeline"
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ── Compiler warnings ────────────────────────────────────────────────────────
add_compile_options(
    -Wall -Wextra -Wpedantic -Wshadow
    -Wformat=2 -Wconversion -Wsign-conversion
)

# Release-mode optimizations for the validation hot path
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")

# ── Include paths ────────────────────────────────────────────────────────────
include_directories(${PROJECT_SOURCE_DIR}/include)

# ── Source files ─────────────────────────────────────────────────────────────
set(LIB_SOURCES
    src/parser/parser.cpp
    src/validator/validator.cpp
    src/reporter/reporter.cpp
)

# ── Static library (shared by main, tests, benchmarks) ───────────────────────
add_library(ohlcv_lib STATIC ${LIB_SOURCES})
target_include_directories(ohlcv_lib PUBLIC ${PROJECT_SOURCE_DIR}/include)

# ── Main executable ──────────────────────────────────────────────────────────
add_executable(ohlcv_pipeline src/main.cpp)
target_link_libraries(ohlcv_pipeline PRIVATE ohlcv_lib)

# ── Fetch doctest (header-only test framework) ───────────────────────────────
include(FetchContent)
FetchContent_Declare(
    doctest
    GIT_REPOSITORY https://github.com/doctest/doctest.git
    GIT_TAG        v2.4.11
)
FetchContent_MakeAvailable(doctest)

# ── Test executables ─────────────────────────────────────────────────────────
enable_testing()

add_executable(test_parser    tests/test_parser.cpp)
target_link_libraries(test_parser PRIVATE ohlcv_lib doctest_with_main)
add_test(NAME ParserTests COMMAND test_parser)

add_executable(test_validator tests/test_validator.cpp)
target_link_libraries(test_validator PRIVATE ohlcv_lib doctest_with_main)
add_test(NAME ValidatorTests COMMAND test_validator)

add_executable(test_integration tests/test_integration.cpp)
target_link_libraries(test_integration PRIVATE ohlcv_lib doctest_with_main)
add_test(NAME IntegrationTests COMMAND test_integration)

# ── Benchmark executable ────────────────────────────────────────────────────
add_executable(ohlcv_bench benchmarks/benchmark.cpp)
target_link_libraries(ohlcv_bench PRIVATE ohlcv_lib)
