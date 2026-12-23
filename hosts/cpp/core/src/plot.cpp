#include "lunebar/core/plot.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <ranges>

namespace lunebar::core {

namespace {

constexpr float kBarGap = 1.0F;
// Below this a slot is too narrow to leave a gap.
constexpr float kGapMinimumSlot = 3.0F;

auto finite_values(std::span<const double> values) {
    return values | std::views::filter([](double value) { return std::isfinite(value); });
}

} // namespace

std::optional<Plot> Plot::make(std::span<const double> values, double min, double max,
                               bool from_zero, float width, float height) {
    // Not `width <= 0`: a NaN or infinite box compares false and would reach the points.
    if (!(std::isfinite(width) && std::isfinite(height) && width > 0 && height > 0)) {
        return std::nullopt;
    }
    // A filter view is not const-iterable.
    auto finite = finite_values(values);
    if (std::ranges::empty(finite)) {
        return std::nullopt;
    }
    const auto [lowest, highest] = std::ranges::minmax(finite);
    const double data_low = from_zero ? std::min(lowest, 0.0) : lowest;
    double low = std::isfinite(min) ? min : data_low;
    // A `min` above the data (or above `max`) leaves a flat range, never an inverted one.
    double high = std::max(std::isfinite(max) ? max : highest, low);
    if (high - low <= std::numeric_limits<double>::epsilon()) {
        low -= 0.5;
        high += 0.5;
    }
    return Plot(low, high, width, height);
}

float Plot::y(double value) const noexcept {
    const double share = std::clamp((value - low_) / (high_ - low_), 0.0, 1.0);
    return static_cast<float>(static_cast<double>(height_) * (1.0 - share));
}

std::vector<PlotPoint> Plot::points(std::span<const double> values) const {
    const auto kept = finite_values(values) | std::ranges::to<std::vector>();
    if (kept.empty()) {
        return {};
    }
    if (kept.size() == 1) {
        return {{0, y(kept[0])}, {width_, y(kept[0])}};
    }
    const float step = width_ / static_cast<float>(kept.size() - 1);
    std::vector<PlotPoint> points;
    points.reserve(kept.size());
    for (const auto [i, value] : std::views::enumerate(kept)) {
        points.push_back({static_cast<float>(i) * step, y(value)});
    }
    return points;
}

std::vector<PlotBar> Plot::bars(std::span<const double> values) const {
    const auto kept = finite_values(values) | std::ranges::to<std::vector>();
    if (kept.empty()) {
        return {};
    }
    const float slot = width_ / static_cast<float>(kept.size());
    const float gap = slot > kGapMinimumSlot ? kBarGap : 0.0F;
    const float base = y(0.0);
    std::vector<PlotBar> bars;
    bars.reserve(kept.size());
    for (const auto [i, value] : std::views::enumerate(kept)) {
        const float top = std::min(y(value), base);
        const float bottom = std::max(y(value), base);
        bars.push_back({static_cast<float>(i) * slot, top, slot - gap, bottom - top});
    }
    return bars;
}

} // namespace lunebar::core
