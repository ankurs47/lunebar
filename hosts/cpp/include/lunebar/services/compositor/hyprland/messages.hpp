#pragma once

// Hyprland's `j/` replies, with only the fields Lunebar reads, and the snapshot made of them.

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::compositor::hyprland {

/// The requests a snapshot is made of, in `Snapshot::parse`'s order.
inline constexpr std::array<std::string_view, 6> kQueries = {
    "j/monitors", "j/workspaces", "j/clients", "j/devices", "j/activewindow", "j/submap"};

struct Monitor {
    std::int64_t id = 0;
    std::string name;
    bool focused = false;
    std::int64_t active_workspace = 0;

    [[nodiscard]] bool operator==(const Monitor&) const = default;
};

struct WorkspaceInfo {
    std::int64_t id = 0;
    std::string name;
    /// The monitor's name.
    std::string monitor;

    [[nodiscard]] bool special() const { return name.starts_with("special:"); }
    [[nodiscard]] bool operator==(const WorkspaceInfo&) const = default;
};

struct Client {
    std::string address;
    bool mapped = false;
    bool hidden = false;
    std::int64_t workspace = 0;
    /// The monitor's id.
    std::int64_t monitor = 0;
    std::string app_class;
    std::string title;
    bool floating = false;
    /// Flags since Hyprland 0.42 (1 maximized, 2 fullscreen), a boolean before (1 for true).
    std::int64_t fullscreen_flags = 0;

    [[nodiscard]] bool fullscreen() const { return (fullscreen_flags & 2) != 0; }
    [[nodiscard]] bool operator==(const Client&) const = default;
};

struct Keyboard {
    /// The configured layouts, comma-separated: `us,de`.
    std::string layout;
    std::optional<std::size_t> active_layout_index;
    bool main = false;

    [[nodiscard]] bool operator==(const Keyboard&) const = default;
};

/// Hyprland's state from one round of `kQueries`.
struct Snapshot {
    std::vector<Monitor> monitors;
    std::vector<WorkspaceInfo> workspaces;
    std::vector<Client> clients;
    std::optional<Keyboard> keyboard;
    /// The focused window's id.
    std::optional<std::string> active;
    /// None in the default submap.
    std::optional<std::string> submap;

    /// The snapshot from the replies to `kQueries`, in order. Throws `core::Error` naming the
    /// query whose reply was not what Hyprland sends.
    [[nodiscard]] static Snapshot parse(std::span<const std::string> replies);

    [[nodiscard]] bool operator==(const Snapshot&) const = default;
};

/// Dispatches take Lua when Hyprland runs a Lua config: `j/status` says which config is in use,
/// and a Hyprland without Lua doesn't know the request.
[[nodiscard]] bool lua_config(std::string_view status);

/// A window's id: its address without `0x`, as events write it.
[[nodiscard]] std::string_view id(std::string_view address);

/// `submap>>` names it, empty for the default; `j/submap` says `default`.
[[nodiscard]] std::optional<std::string> submap_name(std::string_view name);

} // namespace lunebar::services::compositor::hyprland
