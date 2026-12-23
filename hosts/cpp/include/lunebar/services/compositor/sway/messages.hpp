#pragma once

// Sway's replies and events (sway-ipc(7)), with only the fields Lunebar reads, and the snapshot
// made of them.

#include "lunebar/services/compositor/sway/ipc.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace lunebar::services::compositor::sway {

/// The requests a snapshot is made of, in `Snapshot::parse`'s order.
inline constexpr std::array<std::uint32_t, 4> kQueries = {kGetWorkspaces, kGetTree, kGetInputs,
                                                          kGetBindingState};

/// The events the backend subscribes to.
inline constexpr std::string_view kEvents = R"(["workspace","window","mode","input","output"])";

struct WorkspaceInfo {
    std::uint64_t id = 0;
    std::string name;
    std::string output;
    bool focused = false;
    bool visible = false;
    bool urgent = false;

    [[nodiscard]] bool operator==(const WorkspaceInfo&) const = default;
};

/// A node of the layout tree: the root, an output, a workspace, a container or a window.
struct Node {
    std::uint64_t id = 0;
    std::string kind;
    std::optional<std::string> name;
    /// Set on windows only.
    std::optional<std::int64_t> pid;
    std::optional<std::string> app_id;
    /// An Xwayland window's X class.
    std::optional<std::string> window_class;
    bool focused = false;
    bool urgent = false;
    int fullscreen_mode = 0;
    std::vector<Node> nodes;
    std::vector<Node> floating_nodes;

    [[nodiscard]] bool operator==(const Node&) const = default;
};

struct Input {
    std::string kind;
    std::vector<std::string> layout_names;
    std::optional<std::size_t> active_layout_index;

    [[nodiscard]] bool operator==(const Input&) const = default;
};

struct Snapshot {
    std::vector<WorkspaceInfo> workspaces;
    Node tree;
    std::vector<Input> inputs;
    std::string mode;

    /// The snapshot from the replies to `kQueries`, in order. Throws `core::Error` naming the
    /// reply that isn't Sway's.
    [[nodiscard]] static Snapshot parse(const std::vector<std::string>& replies);
};

namespace event {

/// The binding mode changed to this one.
struct Mode {
    std::string name;
    [[nodiscard]] bool operator==(const Mode&) const = default;
};

/// A window's title changed.
struct Title {
    std::uint64_t id = 0;
    std::string title;
    [[nodiscard]] bool operator==(const Title&) const = default;
};

/// Something else changed: the lists need a new snapshot.
struct Changed {
    [[nodiscard]] bool operator==(const Changed&) const = default;
};

} // namespace event

using Event = std::variant<event::Mode, event::Title, event::Changed>;

/// The event in `message`; none for a reply.
[[nodiscard]] std::optional<Event> event_of(const Message& message);

/// Whether every command of a `kRunCommand` reply succeeded, or the first error.
[[nodiscard]] std::expected<void, std::string> outcome(std::string_view reply);

} // namespace lunebar::services::compositor::sway
