#pragma once

// Niri's IPC messages (niri-ipc's `Event`, `Workspace`, `Window`), with only the fields Lunebar
// reads. Fields newer than the oldest supported Niri have defaults.

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace lunebar::services::compositor::niri {

struct WorkspaceInfo {
    std::uint64_t id = 0;
    std::uint32_t idx = 0;
    std::optional<std::string> name;
    std::optional<std::string> output;
    bool is_urgent = false;
    bool is_active = false;
    bool is_focused = false;

    [[nodiscard]] bool operator==(const WorkspaceInfo&) const = default;
};

struct Layout {
    /// 1-based column and tile in the column; none when floating.
    std::optional<std::pair<std::uint32_t, std::uint32_t>> pos_in_scrolling_layout;

    [[nodiscard]] bool operator==(const Layout&) const = default;
};

struct WindowInfo {
    std::uint64_t id = 0;
    std::optional<std::string> title;
    std::optional<std::string> app_id;
    std::optional<std::uint64_t> workspace_id;
    bool is_focused = false;
    bool is_floating = false;
    bool is_urgent = false;
    Layout layout;

    [[nodiscard]] bool operator==(const WindowInfo&) const = default;
};

namespace event {

struct WorkspacesChanged {
    std::vector<WorkspaceInfo> workspaces;

    [[nodiscard]] bool operator==(const WorkspacesChanged&) const = default;
};
struct WorkspaceUrgencyChanged {
    std::uint64_t id = 0;
    bool urgent = false;

    [[nodiscard]] bool operator==(const WorkspaceUrgencyChanged&) const = default;
};
struct WorkspaceActivated {
    std::uint64_t id = 0;
    bool focused = false;

    [[nodiscard]] bool operator==(const WorkspaceActivated&) const = default;
};
struct WindowsChanged {
    std::vector<WindowInfo> windows;

    [[nodiscard]] bool operator==(const WindowsChanged&) const = default;
};
struct WindowOpenedOrChanged {
    WindowInfo window;

    [[nodiscard]] bool operator==(const WindowOpenedOrChanged&) const = default;
};
struct WindowClosed {
    std::uint64_t id = 0;

    [[nodiscard]] bool operator==(const WindowClosed&) const = default;
};
struct WindowFocusChanged {
    std::optional<std::uint64_t> id;

    [[nodiscard]] bool operator==(const WindowFocusChanged&) const = default;
};
struct WindowUrgencyChanged {
    std::uint64_t id = 0;
    bool urgent = false;

    [[nodiscard]] bool operator==(const WindowUrgencyChanged&) const = default;
};
struct WindowLayoutsChanged {
    std::vector<std::pair<std::uint64_t, Layout>> changes;

    [[nodiscard]] bool operator==(const WindowLayoutsChanged&) const = default;
};
struct KeyboardLayoutsChanged {
    std::vector<std::string> names;
    std::uint32_t current_idx = 0;

    [[nodiscard]] bool operator==(const KeyboardLayoutsChanged&) const = default;
};
struct KeyboardLayoutSwitched {
    std::uint32_t idx = 0;

    [[nodiscard]] bool operator==(const KeyboardLayoutSwitched&) const = default;
};
struct OverviewOpenedOrClosed {
    bool is_open = false;

    [[nodiscard]] bool operator==(const OverviewOpenedOrClosed&) const = default;
};

} // namespace event

/// The events Lunebar reads; the rest are skipped.
using Event =
    std::variant<event::WorkspacesChanged, event::WorkspaceUrgencyChanged,
                 event::WorkspaceActivated, event::WindowsChanged, event::WindowOpenedOrChanged,
                 event::WindowClosed, event::WindowFocusChanged, event::WindowUrgencyChanged,
                 event::WindowLayoutsChanged, event::KeyboardLayoutsChanged,
                 event::KeyboardLayoutSwitched, event::OverviewOpenedOrClosed>;

/// What one line of the socket says: an event Lunebar reads, none for anything else (other
/// events, `{"Ok": ...}` replies), or an error for `{"Err": ...}` and malformed lines.
[[nodiscard]] std::expected<std::optional<Event>, std::string> parse_line(std::string_view line);

} // namespace lunebar::services::compositor::niri
