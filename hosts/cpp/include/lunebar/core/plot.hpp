#pragma once

#include <optional>
#include <span>
#include <vector>

namespace lunebar::core {

struct PlotPoint {
    float x = 0;
    float y = 0;

    bool operator==(const PlotPoint&) const = default;
};

/// A bar's box: `top` is the distance from the top of the plot.
struct PlotBar {
    float x = 0;
    float top = 0;
    float width = 0;
    float height = 0;

    bool operator==(const PlotBar&) const = default;
};

/// Where a graph's values go in its box: the value range and the points, with no drawing, so the
/// geometry is tested on its own. Values that are not finite are left out everywhere.
class Plot {
public:
    /// The range `min`..`max`, each the data's own when not finite; a flat range is widened so the
    /// line sits in the middle. Bars stand on zero unless `min` is given. None for an empty box
    /// or without a finite value.
    [[nodiscard]] static std::optional<Plot> make(std::span<const double> values, double min,
                                                  double max, bool from_zero, float width,
                                                  float height);

    [[nodiscard]] double low() const noexcept { return low_; }
    [[nodiscard]] double high() const noexcept { return high_; }
    [[nodiscard]] float width() const noexcept { return width_; }
    [[nodiscard]] float height() const noexcept { return height_; }

    /// The height of `value`, from the top, clamped to the box.
    [[nodiscard]] float y(double value) const noexcept;
    /// Each value's point, spread evenly from the left edge to the right; one value spans the box.
    [[nodiscard]] std::vector<PlotPoint> points(std::span<const double> values) const;
    /// One bar per value, standing on zero (or the nearest edge).
    [[nodiscard]] std::vector<PlotBar> bars(std::span<const double> values) const;

private:
    Plot(double low, double high, float width, float height) noexcept
        : low_(low), high_(high), width_(width), height_(height) {}

    double low_;
    double high_;
    float width_;
    float height_;
};

} // namespace lunebar::core
