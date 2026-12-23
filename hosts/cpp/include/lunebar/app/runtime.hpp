#pragma once

#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/engine.hpp"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lunebar::app {

/// Whether a runtime is the one filling the bars, or a reload being tried. A pending runtime may
/// only report how loading went; it touches the bars once it is accepted.
enum class Role { Active, Pending };

/// The theme and base stylesheet a config asked for.
struct StyleChoice {
    std::string theme = "default";
    bool base_style = true;
};

/// One JS runtime and what it told the app.
struct Runtime {
    std::shared_ptr<bridge::Bridge> bridge;
    /// Where its `BarProvider` listens (`place_bars`); none until it placed its bars.
    std::shared_ptr<contract::bindings::EventEmitter> bars;
    /// Applied once it runs.
    std::optional<StyleChoice> styles;
    /// The hidden bars' keys it was last told, sorted.
    std::vector<std::string> hidden;
};

} // namespace lunebar::app
