#include "lunebar/services/compositor/hyprland/events.hpp"

#include "lunebar/services/compositor/hyprland/messages.hpp"

#include <algorithm>
#include <array>

namespace lunebar::services::compositor::hyprland {

namespace {

// Events whose change only a new snapshot shows. The v1 twins of these are left out: Hyprland
// sends both. `monitorremoved` stays for Hyprland before `monitorremovedv2`; a batch of events
// refetches once however many say so.
constexpr std::array<std::string_view, 16> kStale = {
    "monitorremoved",     "openwindow",       "movewindowv2",    "changefloatingmode",
    "fullscreen",         "workspacev2",      "focusedmonv2",    "createworkspacev2",
    "destroyworkspacev2", "moveworkspacev2",  "renameworkspace", "activespecialv2",
    "monitoraddedv2",     "monitorremovedv2", "activelayout",    "configreloaded",
};

} // namespace

std::optional<Event> parse_event(std::string_view line) {
    const auto split = line.find(">>");
    if (split == std::string_view::npos) {
        return std::nullopt;
    }
    const auto name = line.substr(0, split);
    const auto data = line.substr(split + 2);
    if (name == "windowtitlev2") {
        const auto comma = data.find(',');
        if (comma == std::string_view::npos) {
            return std::nullopt;
        }
        return event::Title{.id = std::string(id(data.substr(0, comma))),
                            .title = std::string(data.substr(comma + 1))};
    }
    if (name == "activewindowv2") {
        return event::Focus{data.empty() ? std::nullopt : std::optional(std::string(id(data)))};
    }
    if (name == "urgent") {
        return event::Urgent{std::string(id(data))};
    }
    if (name == "closewindow") {
        return event::Closed{std::string(id(data))};
    }
    if (name == "submap") {
        return event::Submap{submap_name(data)};
    }
    if (std::ranges::contains(kStale, name)) {
        return event::Stale{};
    }
    return std::nullopt;
}

} // namespace lunebar::services::compositor::hyprland
