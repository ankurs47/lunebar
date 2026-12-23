#pragma once

// Hyprland's state: the last snapshot with the in-place events applied on top, and urgency, which
// only events report.

#include "lunebar/services/compositor/hyprland/events.hpp"
#include "lunebar/services/compositor/hyprland/messages.hpp"
#include "lunebar/services/compositor/items.hpp"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lunebar::services::compositor::hyprland {

class State {
public:
    [[nodiscard]] bool ready() const noexcept { return snapshot_.has_value(); }
    void set(Snapshot snapshot) { snapshot_ = std::move(snapshot); }

    /// Applies `event`; false if only a new snapshot can show it.
    [[nodiscard]] bool apply(const Event& event);

    /// By output, then index; special workspaces left out. A workspace's index is its place among
    /// its output's workspaces by id, named ones (negative ids) last.
    [[nodiscard]] std::vector<Workspace> workspaces() const;
    /// In Hyprland's order; unmapped and hidden windows left out.
    [[nodiscard]] std::vector<Window> windows() const;
    /// The main keyboard's layouts, by the names Hyprland is configured with (`us`, `de`):
    /// Hyprland reports the full name of the active one only.
    [[nodiscard]] KeyboardLayouts keyboard_layouts() const;
    [[nodiscard]] std::optional<std::string> submap() const;

private:
    [[nodiscard]] Workspace workspace_item(const Snapshot& snapshot, const WorkspaceInfo& info,
                                           std::uint32_t index) const;
    [[nodiscard]] Window window_item(const Snapshot& snapshot, const Client& client) const;
    [[nodiscard]] bool urgent(const Client& client) const;
    [[nodiscard]] Client* client(std::string_view window);

    std::optional<Snapshot> snapshot_;
    /// Urgent windows' ids, until focused or closed. Hyprland can report urgency before the
    /// window's snapshot, so ids without a window are kept.
    std::set<std::string, std::less<>> urgent_;
};

} // namespace lunebar::services::compositor::hyprland
