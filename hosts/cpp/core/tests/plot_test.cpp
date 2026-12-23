#include "lunebar/core/plot.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <optional>
#include <vector>

using namespace lunebar::core;

namespace {

constexpr double kAuto = std::numeric_limits<double>::quiet_NaN();

std::optional<Plot> make(const std::vector<double>& values, double min = kAuto, double max = kAuto,
                         bool from_zero = false, float width = 10, float height = 10) {
    return Plot::make(values, min, max, from_zero, width, height);
}

} // namespace

TEST_CASE("the range is the data's unless given", "[core][plot]") {
    const auto data = make({2, 6, 4});
    CHECK(data->low() == 2);
    CHECK(data->high() == 6);
    const auto given = make({2, 6}, 0, 100);
    CHECK(given->low() == 0);
    CHECK(given->high() == 100);
}

TEST_CASE("bars stand on zero and a flat range is widened", "[core][plot]") {
    const auto bars = make({2, 6}, kAuto, kAuto, true);
    CHECK(bars->low() == 0);
    CHECK(bars->high() == 6);
    const auto flat = make({5, 5});
    CHECK(flat->low() == 4.5);
    CHECK(flat->high() == 5.5);
}

TEST_CASE("a min above the data or max never inverts the range", "[core][plot]") {
    const auto above = make({2, 6}, 10);
    CHECK(above->low() == 9.5);
    CHECK(above->high() == 10.5);
    CHECK(make({2}, 10, 5)->high() > make({2}, 10, 5)->low());
}

TEST_CASE("an empty box or no finite value has no plot", "[core][plot]") {
    CHECK_FALSE(make({1}, kAuto, kAuto, false, 0, 10));
    CHECK_FALSE(make({1}, kAuto, kAuto, false, std::nanf(""), 10));
    CHECK_FALSE(make({1}, kAuto, kAuto, false, 10, INFINITY));
    CHECK_FALSE(make({}));
    CHECK_FALSE(make({kAuto, INFINITY}));
}

TEST_CASE("points spread across the width and clamp to the box", "[core][plot]") {
    const auto plot = make({0}, 0, 10, false, 20, 10);
    const std::vector<double> values{0, 5, 20};
    CHECK(plot->points(values) == std::vector<PlotPoint>{{0, 10}, {10, 5}, {20, 0}});
    const std::vector<double> one{5};
    CHECK(plot->points(one) == std::vector<PlotPoint>{{0, 5}, {20, 5}});
    const std::vector<double> gaps{0, kAuto, 20};
    CHECK(plot->points(gaps) == std::vector<PlotPoint>{{0, 10}, {20, 0}});
}

TEST_CASE("bars fill their slots with a gap", "[core][plot]") {
    const auto plot = make({0}, 0, 10, true, 20, 10);
    const std::vector<double> values{5, 10};
    CHECK(plot->bars(values) == std::vector<PlotBar>{{0, 5, 9, 5}, {10, 0, 9, 10}});
    const auto narrow = make({0}, -10, 10, true, 4, 10);
    const std::vector<double> negative{-10};
    CHECK(narrow->bars(negative) == std::vector<PlotBar>{{0, 5, 3, 5}});
}
