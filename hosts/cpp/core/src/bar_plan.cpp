#include "lunebar/core/bar_plan.hpp"

#include <algorithm>
#include <set>

namespace lunebar::core {

WindowPlan plan_windows(const std::vector<OpenWindow>& open, const std::vector<Placement>& wanted) {
    WindowPlan plan;
    for (const auto& window : open) {
        // Only the first placement of a key counts: a key wanted twice gets one window, made
        // from that one, whatever was open before.
        const auto first = std::ranges::find(wanted, window.key, &Placement::key);
        const bool same = first != wanted.end() && first->output == window.output &&
                          first->window == window.options;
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
