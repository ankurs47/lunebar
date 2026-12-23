#include "lunebar/services/compositor/niri/events.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <format>

namespace lunebar::services::compositor::niri {

using Json = nlohmann::json;

namespace {

std::optional<std::string> text_of(const Json& json, const char* key) {
    const auto found = json.find(key);
    if (found == json.end() || found->is_null()) {
        return std::nullopt;
    }
    return found->get<std::string>();
}

bool flag_of(const Json& json, const char* key) {
    const auto found = json.find(key);
    return found != json.end() && found->get<bool>();
}

Layout layout_of(const Json& json) {
    Layout layout;
    const auto position = json.find("pos_in_scrolling_layout");
    if (position != json.end() && !position->is_null()) {
        layout.pos_in_scrolling_layout =
            std::pair(position->at(0).get<std::uint32_t>(), position->at(1).get<std::uint32_t>());
    }
    return layout;
}

WorkspaceInfo workspace_of(const Json& json) {
    return {.id = json.at("id").get<std::uint64_t>(),
            .idx = json.at("idx").get<std::uint32_t>(),
            .name = text_of(json, "name"),
            .output = text_of(json, "output"),
            .is_urgent = flag_of(json, "is_urgent"),
            .is_active = json.at("is_active").get<bool>(),
            .is_focused = json.at("is_focused").get<bool>()};
}

WindowInfo window_of(const Json& json) {
    WindowInfo window;
    window.id = json.at("id").get<std::uint64_t>();
    window.title = text_of(json, "title");
    window.app_id = text_of(json, "app_id");
    if (const auto workspace = json.find("workspace_id");
        workspace != json.end() && !workspace->is_null()) {
        window.workspace_id = workspace->get<std::uint64_t>();
    }
    window.is_focused = json.at("is_focused").get<bool>();
    window.is_floating = flag_of(json, "is_floating");
    window.is_urgent = flag_of(json, "is_urgent");
    if (const auto layout = json.find("layout"); layout != json.end()) {
        window.layout = layout_of(*layout);
    }
    return window;
}

template <typename Item, typename Read> std::vector<Item> list_of(const Json& json, Read read) {
    std::vector<Item> items;
    for (const auto& each : json) {
        items.push_back(read(each));
    }
    return items;
}

Event parse_event(const std::string& name, const Json& content) {
    if (name == "WorkspacesChanged") {
        return event::WorkspacesChanged{
            list_of<WorkspaceInfo>(content.at("workspaces"), workspace_of)};
    }
    if (name == "WorkspaceUrgencyChanged") {
        return event::WorkspaceUrgencyChanged{content.at("id").get<std::uint64_t>(),
                                              content.at("urgent").get<bool>()};
    }
    if (name == "WorkspaceActivated") {
        return event::WorkspaceActivated{content.at("id").get<std::uint64_t>(),
                                         content.at("focused").get<bool>()};
    }
    if (name == "WindowsChanged") {
        return event::WindowsChanged{list_of<WindowInfo>(content.at("windows"), window_of)};
    }
    if (name == "WindowOpenedOrChanged") {
        return event::WindowOpenedOrChanged{window_of(content.at("window"))};
    }
    if (name == "WindowClosed") {
        return event::WindowClosed{content.at("id").get<std::uint64_t>()};
    }
    if (name == "WindowFocusChanged") {
        const auto& id = content.at("id");
        return event::WindowFocusChanged{id.is_null() ? std::nullopt
                                                      : std::optional(id.get<std::uint64_t>())};
    }
    if (name == "WindowUrgencyChanged") {
        return event::WindowUrgencyChanged{content.at("id").get<std::uint64_t>(),
                                           content.at("urgent").get<bool>()};
    }
    if (name == "WindowLayoutsChanged") {
        return event::WindowLayoutsChanged{list_of<std::pair<std::uint64_t, Layout>>(
            content.at("changes"), [](const Json& change) {
                return std::pair(change.at(0).get<std::uint64_t>(), layout_of(change.at(1)));
            })};
    }
    if (name == "KeyboardLayoutsChanged") {
        const auto& layouts = content.at("keyboard_layouts");
        return event::KeyboardLayoutsChanged{layouts.at("names").get<std::vector<std::string>>(),
                                             layouts.at("current_idx").get<std::uint32_t>()};
    }
    if (name == "KeyboardLayoutSwitched") {
        return event::KeyboardLayoutSwitched{content.at("idx").get<std::uint32_t>()};
    }
    return event::OverviewOpenedOrClosed{content.at("is_open").get<bool>()};
}

constexpr std::array<std::string_view, 12> kRead = {
    "WorkspacesChanged",      "WorkspaceUrgencyChanged", "WorkspaceActivated",
    "WindowsChanged",         "WindowOpenedOrChanged",   "WindowClosed",
    "WindowFocusChanged",     "WindowUrgencyChanged",    "WindowLayoutsChanged",
    "KeyboardLayoutsChanged", "KeyboardLayoutSwitched",  "OverviewOpenedOrClosed",
};

} // namespace

std::expected<std::optional<Event>, std::string> parse_line(std::string_view line) {
    Json json;
    try {
        json = Json::parse(line);
    } catch (const Json::parse_error& error) {
        return std::unexpected(std::format("bad message: {}", error.what()));
    }
    if (!json.is_object() || json.empty()) {
        return std::unexpected("an object with no key");
    }
    // Niri writes `{"Name": content}`: the name says what the content is.
    const auto first = json.begin();
    const auto& name = first.key();
    const auto& content = first.value();
    if (name == "Err") {
        return std::unexpected(content.is_string() ? content.get<std::string>()
                                                   : std::format("bad Err: {}", content.dump()));
    }
    if (std::ranges::find(kRead, name) == kRead.end()) {
        return std::optional<Event>();
    }
    try {
        return std::optional<Event>(parse_event(name, content));
    } catch (const Json::exception& error) {
        return std::unexpected(std::format("bad {}: {}", name, error.what()));
    }
}

} // namespace lunebar::services::compositor::niri
