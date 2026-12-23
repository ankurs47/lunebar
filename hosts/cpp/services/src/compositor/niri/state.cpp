#include "lunebar/services/compositor/niri/state.hpp"

#include <algorithm>
#include <tuple>

namespace lunebar::services::compositor::niri {

namespace {

template <typename... Handlers> struct Overloaded : Handlers... {
    using Handlers::operator()...;
};

Workspace workspace_item(const WorkspaceInfo& info) {
    Workspace item;
    item.id = std::to_string(info.id);
    item.index = info.idx;
    item.name = info.name;
    item.output = info.output;
    item.active = info.is_active;
    item.focused = info.is_focused;
    item.urgent = info.is_urgent;
    return item;
}

} // namespace

void State::apply(const Event& event) {
    std::visit(
        Overloaded{
            [&](const event::WorkspacesChanged& changed) { workspaces_ = changed.workspaces; },
            [&](const event::WorkspaceUrgencyChanged& changed) {
                if (auto* const found = workspace(changed.id)) {
                    found->is_urgent = changed.urgent;
                }
            },
            [&](const event::WorkspaceActivated& activated) {
                activate(activated.id, activated.focused);
            },
            [&](const event::WindowsChanged& changed) { windows_ = changed.windows; },
            [&](const event::WindowOpenedOrChanged& changed) { put(changed.window); },
            [&](const event::WindowClosed& closed) {
                if (windows_) {
                    std::erase_if(*windows_,
                                  [&](const WindowInfo& each) { return each.id == closed.id; });
                }
            },
            [&](const event::WindowFocusChanged& changed) {
                if (!windows_) {
                    return;
                }
                for (auto& each : *windows_) {
                    each.is_focused = each.id == changed.id;
                }
            },
            [&](const event::WindowUrgencyChanged& changed) {
                if (auto* const found = window(changed.id)) {
                    found->is_urgent = changed.urgent;
                }
            },
            [&](const event::WindowLayoutsChanged& changed) {
                for (const auto& [id, layout] : changed.changes) {
                    if (auto* const found = window(id)) {
                        found->layout = layout;
                    }
                }
            },
            [&](const event::KeyboardLayoutsChanged& changed) {
                keyboard_layouts_ =
                    KeyboardLayouts{.names = changed.names, .current = changed.current_idx};
            },
            [&](const event::KeyboardLayoutSwitched& switched) {
                if (keyboard_layouts_) {
                    keyboard_layouts_->current = switched.idx;
                }
            },
            [&](const event::OverviewOpenedOrClosed& changed) { overview_ = changed.is_open; },
        },
        event);
}

std::vector<Workspace> State::workspaces() const {
    std::vector<Workspace> items;
    if (!workspaces_) {
        return items;
    }
    for (const auto& info : *workspaces_) {
        items.push_back(workspace_item(info));
    }
    std::ranges::sort(items, [](const Workspace& left, const Workspace& right) {
        return std::tie(left.output, left.index) < std::tie(right.output, right.index);
    });
    return items;
}

std::vector<Window> State::windows() const {
    std::vector<const WindowInfo*> listed;
    if (!windows_) {
        return {};
    }
    for (const auto& info : *windows_) {
        listed.push_back(&info);
    }
    std::ranges::sort(listed, {}, &WindowInfo::id);
    std::vector<Window> items;
    items.reserve(listed.size());
    for (const auto* const info : listed) {
        items.push_back(window_item(*info));
    }
    return items;
}

Lists State::lists() const {
    Lists lists;
    lists.workspaces = workspaces();
    lists.windows = windows();
    lists.keyboard_layouts = keyboard_layouts();
    lists.overview = overview();
    return lists;
}

// The workspace is now active on its output, and focused overall if `focused`.
void State::activate(std::uint64_t id, bool focused) {
    const auto* const found = workspace(id);
    if (found == nullptr) {
        return;
    }
    // A reference: the loop sets flags, never `output`. (A copy trips gcc's -Wmaybe-uninitialized
    // at -O3.)
    const auto& output = found->output;
    for (auto& each : *workspaces_) {
        if (each.output == output) {
            each.is_active = each.id == id;
        }
        if (focused) {
            each.is_focused = each.id == id;
        }
    }
}

// Adds or replaces `window`; a newly focused window unfocuses the rest. Before the window list
// it's dropped: the list will hold it.
void State::put(WindowInfo window) {
    if (!windows_) {
        return;
    }
    if (window.is_focused) {
        for (auto& each : *windows_) {
            each.is_focused = false;
        }
    }
    if (auto* const existing = this->window(window.id)) {
        *existing = std::move(window);
    } else {
        windows_->push_back(std::move(window));
    }
}

Window State::window_item(const WindowInfo& info) const {
    const WorkspaceInfo* home = nullptr;
    if (info.workspace_id && workspaces_) {
        const auto found = std::ranges::find(*workspaces_, *info.workspace_id, &WorkspaceInfo::id);
        home = found != workspaces_->end() ? &*found : nullptr;
    }
    Window item;
    item.id = std::to_string(info.id);
    item.title = info.title.value_or("");
    item.app_id = info.app_id.value_or("");
    if (info.workspace_id) {
        item.workspace = std::to_string(*info.workspace_id);
    }
    if (home != nullptr) {
        item.output = home->output;
    }
    item.focused = info.is_focused;
    item.urgent = info.is_urgent;
    item.floating = info.is_floating;
    // Niri's IPC doesn't report fullscreen.
    item.fullscreen = false;
    if (info.layout.pos_in_scrolling_layout) {
        item.column = info.layout.pos_in_scrolling_layout->first;
    }
    return item;
}

WorkspaceInfo* State::workspace(std::uint64_t id) {
    if (!workspaces_) {
        return nullptr;
    }
    const auto found = std::ranges::find(*workspaces_, id, &WorkspaceInfo::id);
    return found != workspaces_->end() ? &*found : nullptr;
}

WindowInfo* State::window(std::uint64_t id) {
    if (!windows_) {
        return nullptr;
    }
    const auto found = std::ranges::find(*windows_, id, &WindowInfo::id);
    return found != windows_->end() ? &*found : nullptr;
}

} // namespace lunebar::services::compositor::niri
