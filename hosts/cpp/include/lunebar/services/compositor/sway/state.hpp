#pragma once

// The lists as Sway's last snapshot and the in-place events since give them.

#include "lunebar/services/compositor/items.hpp"
#include "lunebar/services/compositor/sway/messages.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lunebar::services::compositor::sway {

class State {
public:
    void set(Snapshot snapshot) { snapshot_ = std::move(snapshot); }

    /// Applies `event` if it can be applied in place; false if a new snapshot is needed.
    [[nodiscard]] bool apply(const Event& event);

    /// The workspaces in Sway's order (by output, then position), numbered on their output.
    [[nodiscard]] std::vector<Workspace> workspaces() const;
    /// The windows in tree order; the scratchpad's are left out.
    [[nodiscard]] std::vector<Window> windows() const;
    /// The first keyboard's layouts, by the names Sway gives them (`English (US)`).
    [[nodiscard]] KeyboardLayouts keyboard_layouts() const;
    /// The binding mode; none for the default one.
    [[nodiscard]] std::optional<std::string> mode() const;
    /// The workspace `id`'s name, which Sway's commands take.
    [[nodiscard]] std::optional<std::string> workspace_name(const std::string& id) const;

private:
    std::optional<Snapshot> snapshot_;
};

} // namespace lunebar::services::compositor::sway
