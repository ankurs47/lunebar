#include "lunebar/core/bar_plan.hpp"

#include <algorithm>
#include <set>

namespace lunebar::core {

WindowPlan plan_windows(const std::vector<OpenWindow>& open, const std::vector<Placement>& wanted) {
    WindowPlan plan;
    for (const auto& window : open) {
        const bool same = std::ranges::any_of(wanted, [&window](const Placement& placement) {
            return placement.key == window.key && placement.output == window.output &&
                   placement.window == window.options;
        });
        (same ? plan.keep : plan.remove).push_back(window.key);
    }
    std::set<std::string> seen;
    for (const auto& placement : wanted) {
        if (std::ranges::find(plan.keep, placement.key) == plan.keep.end() &&
            seen.insert(placement.key).second) {
            plan.create.push_back(placement);
        }
    }
    return plan;
}

} // namespace lunebar::core
