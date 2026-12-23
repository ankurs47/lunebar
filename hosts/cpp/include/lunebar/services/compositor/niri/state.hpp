#pragma once

// Niri's state as the event stream builds it: the full lists on connecting, then each change.

#include "lunebar/services/compositor/items.hpp"
#include "lunebar/services/compositor/niri/events.hpp"

#include <optional>
#include <vector>

namespace lunebar::services::compositor::niri {

class State {
public:
    /// The first snapshot is complete: Niri sends each of these once on connecting, in no
    /// promised order. The overview's needs Niri 25.05, the oldest supported.
    [[nodiscard]] bool ready() const noexcept {
        return workspaces_ && windows_ && keyboard_layouts_ && overview_;
    }

    void apply(const Event& event);

    /// By output, then index.
    [[nodiscard]] std::vector<Workspace> workspaces() const;
    /// In the order they opened (Niri's ids increase).
    [[nodiscard]] std::vector<Window> windows() const;
    [[nodiscard]] KeyboardLayouts keyboard_layouts() const {
        return keyboard_layouts_.value_or(KeyboardLayouts());
    }
    [[nodiscard]] bool overview() const noexcept { return overview_.value_or(false); }

    /// Every list, as `Items` publishes them.
    [[nodiscard]] Lists lists() const;

private:
    void activate(std::uint64_t id, bool focused);
    void put(WindowInfo window);
    [[nodiscard]] Window window_item(const WindowInfo& info) const;
    [[nodiscard]] WorkspaceInfo* workspace(std::uint64_t id);
    [[nodiscard]] WindowInfo* window(std::uint64_t id);

    std::optional<std::vector<WorkspaceInfo>> workspaces_;
    std::optional<std::vector<WindowInfo>> windows_;
    std::optional<KeyboardLayouts> keyboard_layouts_;
    std::optional<bool> overview_;
};

} // namespace lunebar::services::compositor::niri
