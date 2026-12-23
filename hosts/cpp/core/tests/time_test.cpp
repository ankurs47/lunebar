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

TEST_CASE("format_time has GLib's directives that libc lacks", "[core][time]") {
    REQUIRE(format_time("%f", kInstant, "UTC") == "500000");
    REQUIRE(format_time("%:z", kInstant, "Asia/Kolkata") == "+05:30");
    REQUIRE(format_time("%:z", kInstant, "America/St_Johns") == "-03:30");
    // Epoch seconds do not depend on the process's own zone.
    REQUIRE(format_time("%s", kInstant, "Asia/Kolkata") == "1767350527");
    REQUIRE(format_time("%%f %%s %%:z", kInstant, "UTC") == "%f %s %:z");
    REQUIRE(format_time("%::z", kInstant, "Asia/Kolkata") == "+05:30:00");
    REQUIRE(format_time("%:::z", kInstant, "Asia/Kolkata") == "+05:30");
    REQUIRE(format_time("%:::z", kInstant, "UTC") == "+00");
    REQUIRE(format_time("%-s|%0s|%_s", kInstant, "Asia/Kolkata") ==
            "1767350527|1767350527|1767350527");
    REQUIRE(format_time("%f", -1, "UTC") == "999999");
}

TEST_CASE("format_time does not let its sentinel join a trailing directive", "[core][time]") {
    // A trailing `%` or modifier must not turn into `%x` and eat the locale's date.
    for (const char* format : {"100%", "%", "%E", "%-", "%5"}) {
        const auto text = format_time(format, kInstant, "UTC");
        CHECK(text.find("2026") == std::string::npos);
        CHECK(text.find("01/02") == std::string::npos);
    }
    REQUIRE(format_time("100%", kInstant, "UTC") == "100%");
}

TEST_CASE("format_time keeps a long or empty result", "[core][time]") {
    REQUIRE(format_time("%300Y", kInstant, "UTC").size() == 300);
    REQUIRE_THROWS_AS(format_time("%9999999Y", kInstant, "UTC"), Error);
}

TEST_CASE("format_time floors a time before the epoch", "[core][time]") {
    REQUIRE(format_time("%F %T", -1, "UTC") == "1969-12-31 23:59:59");
    REQUIRE(format_time("%F %T", -1'000'000, "UTC") == "1969-12-31 23:59:59");
}

TEST_CASE("format_time refuses what it cannot format", "[core][time]") {
    REQUIRE_THROWS_AS(format_time("%H", kInstant, "Mars/Olympus"), Error);
    REQUIRE_THROWS_AS(format_time("%H", INT64_MAX, "UTC"), Error);
    REQUIRE_THROWS_AS(format_time("%H", INT64_MIN, "UTC"), Error);
    // The last second of year 9999 is out of range once a zone adds its offset.
    REQUIRE_THROWS_AS(format_time("%Y", 253'402'300'799'000'000, "Asia/Kolkata"), Error);
    REQUIRE_THROWS_AS(format_time(std::string_view("%H\0%M", 5), kInstant, "UTC"), Error);
}
