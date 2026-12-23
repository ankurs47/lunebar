#pragma once

// Hyprland's event stream (`.socket2.sock`): one `name>>data` line per event. A few events carry
// all they change and apply in place; the rest only say the snapshot is stale.

#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace lunebar::services::compositor::hyprland {

namespace event {

struct Title {
    std::string id;
    std::string title;

    [[nodiscard]] bool operator==(const Title&) const = default;
};
/// No window has focus when `id` is none.
struct Focus {
    std::optional<std::string> id;

    [[nodiscard]] bool operator==(const Focus&) const = default;
};
struct Urgent {
    std::string id;

    [[nodiscard]] bool operator==(const Urgent&) const = default;
};
struct Closed {
    std::string id;

    [[nodiscard]] bool operator==(const Closed&) const = default;
};
struct Submap {
    std::optional<std::string> name;

    [[nodiscard]] bool operator==(const Submap&) const = default;
};
/// Something the snapshot holds changed: fetch it again.
struct Stale {
    [[nodiscard]] bool operator==(const Stale&) const = default;
};

} // namespace event

using Event = std::variant<event::Title, event::Focus, event::Urgent, event::Closed, event::Submap,
                           event::Stale>;

/// The event `line` is, or none for one Lunebar doesn't read.
[[nodiscard]] std::optional<Event> parse_event(std::string_view line);

} // namespace lunebar::services::compositor::hyprland
