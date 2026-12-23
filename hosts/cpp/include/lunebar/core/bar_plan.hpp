#pragma once

#include <array>
#include <string>
#include <vector>

namespace lunebar::core {

enum class BarLayer { Background, Bottom, Top, Overlay };

/// A bar's window, as the JS layer's `BarProvider` describes it.
struct WindowOptions {
    std::string name;
    bool bottom = false;
    BarLayer layer = BarLayer::Top;
    /// 0 lets the content's natural height (CSS) decide.
    int height = 0;
    bool exclusive = true;
    std::string namespace_name = "lunebar";
    std::vector<std::string> classes;
    /// Top, right, bottom, left.
    std::array<int, 4> margin{};
    bool hide_on_fullscreen = false;

    bool operator==(const WindowOptions&) const = default;
};

/// One bar on one output: `main@DP-1`.
struct Placement {
    std::string key;
    std::string output;
    WindowOptions window;

    bool operator==(const Placement&) const = default;
};

/// A window that exists: what a plan compares the wanted placements with.
struct OpenWindow {
    std::string key;
    std::string output;
    WindowOptions options;
};

/// What to do to go from the windows there are to the placements wanted.
struct WindowPlan {
    /// Keys whose window stays as it is.
    std::vector<std::string> keep;
    /// Placements that need a new window (new, or changed options or output).
    std::vector<Placement> create;
    /// Keys whose window goes.
    std::vector<std::string> remove;

    bool operator==(const WindowPlan&) const = default;
};

/// The plan for the `open` windows and the `wanted` placements. A window whose key, output and
/// options are all wanted unchanged survives, so its exclusive zone never drops across a reload.
/// A key wanted twice gets one window, from its first placement: a window per placement would
/// leave the earlier one open with nothing to close it.
[[nodiscard]] WindowPlan plan_windows(const std::vector<OpenWindow>& open,
                                      const std::vector<Placement>& wanted);

} // namespace lunebar::core
