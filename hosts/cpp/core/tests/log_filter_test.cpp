#include "lunebar/core/log_filter.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar::core;

namespace {

LogFilter filter(std::string_view spec) {
    auto parsed = LogFilter::parse(spec);
    REQUIRE(parsed);
    return *parsed;
}

} // namespace

TEST_CASE("a level alone is the threshold for every source", "[core][log]") {
    const auto warn = filter("warn");
    CHECK_FALSE(warn.shows(LogLevel::Info, "network"));
    CHECK(warn.shows(LogLevel::Warn, "network"));
    CHECK(warn.shows(LogLevel::Error, "audio"));
    CHECK(warn.lowest() == LogLevel::Warn);
}

TEST_CASE("a source has a level of its own", "[core][log]") {
    const auto spec = filter("info, network = debug");
    CHECK(spec.shows(LogLevel::Debug, "network"));
    CHECK_FALSE(spec.shows(LogLevel::Debug, "audio"));
    CHECK(spec.shows(LogLevel::Info, "audio"));
    CHECK(spec.lowest() == LogLevel::Debug);
}

TEST_CASE("a source can be quieter than the rest", "[core][log]") {
    const auto spec = filter("debug,tray=error");
    CHECK_FALSE(spec.shows(LogLevel::Warn, "tray"));
    CHECK(spec.shows(LogLevel::Error, "tray"));
    CHECK(spec.shows(LogLevel::Debug, "audio"));
}

TEST_CASE("the last level of a source wins", "[core][log]") {
    const auto spec = filter("network=debug,network=error");
    CHECK_FALSE(spec.shows(LogLevel::Warn, "network"));
}

TEST_CASE("a source alone leaves the rest at info", "[core][log]") {
    const auto spec = filter("network=debug");
    CHECK_FALSE(spec.shows(LogLevel::Debug, "audio"));
    CHECK(spec.shows(LogLevel::Info, "audio"));
}

TEST_CASE("the logging facade follows the filter it is given", "[core][log]") {
    static std::vector<std::string> heard;
    heard.clear();
    const auto previous_level = log_level();
    const auto previous_sink =
        set_log_sink([](LogLevel, std::string_view target, std::string_view message) noexcept {
            heard.push_back(std::string(target) + ": " + std::string(message));
        });
    set_log_filter(filter("warn,network=debug"));
    log_debug("network", "link");
    log_debug("audio", "hidden");
    log_warn("audio", "shown");
    set_log_sink(previous_sink);
    set_log_level(previous_level);
    CHECK(heard == std::vector<std::string>{"network: link", "audio: shown"});
}

TEST_CASE("a spec that is wrong says what is wrong", "[core][log]") {
    CHECK(LogFilter::parse("").error() == "an empty log level: give debug, info, warn or error");
    CHECK(LogFilter::parse("loud").error() ==
          "'loud' isn't a log level: debug, info, warn or error");
    CHECK(LogFilter::parse("network=loud").error() ==
          "'loud' isn't a log level: debug, info, warn or error");
    CHECK(LogFilter::parse("=debug").error() == "'=debug': a source before the '='");
}
