#include "lunebar/core/bar_plan.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar::core;

namespace {

Placement placement(const std::string& key, const std::string& output, int height) {
    WindowOptions options;
    options.name = key.substr(0, key.find('@'));
    options.height = height;
    options.classes = {"bar"};
    return {.key = key, .output = output, .window = options};
}

OpenWindow open(const Placement& placement) {
    return {.key = placement.key, .output = placement.output, .options = placement.window};
}

} // namespace

TEST_CASE("unchanged windows stay, changed ones are replaced", "[core][bars]") {
    const auto a = placement("main@DP-1", "DP-1", 30);
    const auto b = placement("main@DP-2", "DP-2", 30);
    const auto taller = placement("main@DP-2", "DP-2", 40);
    const auto added = placement("side@DP-1", "DP-1", 20);
    const auto plan = plan_windows({open(a), open(b)}, {a, taller, added});
    CHECK(plan.keep == std::vector<std::string>{"main@DP-1"});
    CHECK(plan.remove == std::vector<std::string>{"main@DP-2"});
    CHECK(plan.create == std::vector<Placement>{taller, added});
}

TEST_CASE("a window moved to another output is replaced", "[core][bars]") {
    const auto here = placement("main@x", "DP-1", 30);
    const auto there = placement("main@x", "DP-2", 30);
    const auto plan = plan_windows({open(here)}, {there});
    CHECK(plan.keep.empty());
    CHECK(plan.remove == std::vector<std::string>{"main@x"});
    CHECK(plan.create == std::vector<Placement>{there});
}

TEST_CASE("a key wanted twice is created once", "[core][bars]") {
    const auto first = placement("main@DP-1", "DP-1", 30);
    const auto again = placement("main@DP-1", "DP-1", 40);
    const auto plan = plan_windows({}, {first, again});
    CHECK(plan.create == std::vector<Placement>{first});
}

TEST_CASE("with nothing wanted every window goes", "[core][bars]") {
    const auto a = placement("main@DP-1", "DP-1", 30);
    const auto plan = plan_windows({open(a)}, {});
    CHECK(plan.remove == std::vector<std::string>{"main@DP-1"});
    CHECK(plan.create.empty());
}
