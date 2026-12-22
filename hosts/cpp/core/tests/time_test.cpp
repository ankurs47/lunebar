#include "lunebar/core/error.hpp"
#include "lunebar/core/time.hpp"

#include <catch2/catch_test_macros.hpp>

using lunebar::core::Error;
using lunebar::core::format_time;

namespace {

// 2026-01-02 10:42:07.5 UTC.
constexpr std::int64_t kInstant = 1'767'350'527'500'000;

} // namespace

TEST_CASE("format_time formats an instant in a zone", "[core][time]") {
    REQUIRE(format_time("%F %T", kInstant, "UTC") == "2026-01-02 10:42:07");
    REQUIRE(format_time("%H:%M", kInstant, "Asia/Kolkata") == "16:12");
    REQUIRE(format_time("%z", kInstant, "Asia/Kolkata") == "+0530");
    REQUIRE(format_time("%-d/%-m %V", kInstant, "UTC") == "2/1 01");
    REQUIRE(format_time("", kInstant, "UTC").empty());
    REQUIRE_NOTHROW(format_time("%H", kInstant, std::nullopt));
}

TEST_CASE("format_time floors a time before the epoch", "[core][time]") {
    REQUIRE(format_time("%F %T", -1, "UTC") == "1969-12-31 23:59:59");
    REQUIRE(format_time("%F %T", -1'000'000, "UTC") == "1969-12-31 23:59:59");
}

TEST_CASE("format_time refuses what it cannot format", "[core][time]") {
    REQUIRE_THROWS_AS(format_time("%H", kInstant, "Mars/Olympus"), Error);
    REQUIRE_THROWS_AS(format_time("%H", INT64_MAX, "UTC"), Error);
    REQUIRE_THROWS_AS(format_time("%H", INT64_MIN, "UTC"), Error);
    REQUIRE_THROWS_AS(format_time(std::string_view("%H\0%M", 5), kInstant, "UTC"), Error);
}
