#include "lunebar/services/compositor/hyprland/messages.hpp"

#include "lunebar/core/error.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <format>
#include <ranges>

namespace lunebar::services::compositor::hyprland {

using Json = nlohmann::json;

namespace {

std::string_view first_line(std::string_view text) {
    return text.substr(0, text.find('\n'));
}

// The reply as JSON, or an error naming the query.
Json parsed(std::string_view reply, std::string_view query) {
    try {
        return Json::parse(reply);
    } catch (const Json::exception& error) {
        throw core::Error::failed(
            std::format("{}: {}: {}", query, error.what(), first_line(reply)));
    }
}

// What `read` makes of each element of the list `reply`, or an error naming the query.
template <typename Item, typename Read>
std::vector<Item> list_of(std::string_view reply, std::string_view query, Read read) {
    const auto json = parsed(reply, query);
    try {
        std::vector<Item> items;
        for (const auto& each : json) {
            items.push_back(read(each));
        }
        return items;
    } catch (const Json::exception& error) {
        throw core::Error::failed(
            std::format("{}: {}: {}", query, error.what(), first_line(reply)));
    }
}

Monitor monitor_of(const Json& json) {
    return {.id = json.at("id").get<std::int64_t>(),
            .name = json.at("name").get<std::string>(),
            .focused = json.at("focused").get<bool>(),
            .active_workspace = json.at("activeWorkspace").at("id").get<std::int64_t>()};
}

WorkspaceInfo workspace_of(const Json& json) {
    return {.id = json.at("id").get<std::int64_t>(),
            .name = json.at("name").get<std::string>(),
            .monitor = json.at("monitor").get<std::string>()};
}

std::int64_t fullscreen_flags_of(const Json& json) {
    if (json.is_boolean()) {
        return json.get<bool>() ? 2 : 0;
    }
    return json.get<std::int64_t>();
}

Client client_of(const Json& json) {
    return {.address = json.at("address").get<std::string>(),
            .mapped = json.at("mapped").get<bool>(),
            .hidden = json.at("hidden").get<bool>(),
            .workspace = json.at("workspace").at("id").get<std::int64_t>(),
            .monitor = json.at("monitor").get<std::int64_t>(),
            .app_class = json.at("class").get<std::string>(),
            .title = json.at("title").get<std::string>(),
            .floating = json.at("floating").get<bool>(),
            .fullscreen_flags = fullscreen_flags_of(json.at("fullscreen"))};
}

Keyboard keyboard_of(const Json& json) {
    Keyboard keyboard;
    keyboard.layout = json.at("layout").get<std::string>();
    keyboard.main = json.at("main").get<bool>();
    if (const auto index = json.find("active_layout_index");
        index != json.end() && index->is_number()) {
        keyboard.active_layout_index = index->get<std::size_t>();
    }
    return keyboard;
}

std::optional<Keyboard> main_keyboard(std::string_view reply) {
    const auto json = parsed(reply, "j/devices");
    std::vector<Keyboard> keyboards;
    try {
        for (const auto& each : json.at("keyboards")) {
            keyboards.push_back(keyboard_of(each));
        }
    } catch (const Json::exception& error) {
        throw core::Error::failed(
            std::format("j/devices: {}: {}", error.what(), first_line(reply)));
    }
    const auto main = std::ranges::find(keyboards, true, &Keyboard::main);
    if (main != keyboards.end()) {
        return *main;
    }
    return keyboards.empty() ? std::nullopt : std::optional(keyboards.front());
}

// `{}` when no window has focus.
std::optional<std::string> active_window(std::string_view reply) {
    const auto json = parsed(reply, "j/activewindow");
    const auto address = json.find("address");
    if (address == json.end() || !address->is_string()) {
        return std::nullopt;
    }
    return std::string(id(address->get<std::string>()));
}

std::optional<std::string> submap_of(std::string_view reply) {
    const auto json = parsed(reply, "j/submap");
    if (!json.is_string()) {
        throw core::Error::failed(std::format("j/submap: not a name: {}", first_line(reply)));
    }
    return submap_name(json.get<std::string>());
}

} // namespace

Snapshot Snapshot::parse(std::span<const std::string> replies) {
    if (replies.size() != kQueries.size()) {
        throw core::Error::failed(
            std::format("{} replies for {} queries", replies.size(), kQueries.size()));
    }
    Snapshot snapshot;
    snapshot.monitors = list_of<Monitor>(replies[0], kQueries[0], monitor_of);
    snapshot.workspaces = list_of<WorkspaceInfo>(replies[1], kQueries[1], workspace_of);
    snapshot.clients = list_of<Client>(replies[2], kQueries[2], client_of);
    snapshot.keyboard = main_keyboard(replies[3]);
    snapshot.active = active_window(replies[4]);
    snapshot.submap = submap_of(replies[5]);
    return snapshot;
}

bool lua_config(std::string_view status) {
    const auto json = Json::parse(status, nullptr, false);
    if (!json.is_object()) {
        return false;
    }
    const auto provider = json.find("configProvider");
    return provider != json.end() && provider->is_string() && provider->get<std::string>() == "lua";
}

std::string_view id(std::string_view address) {
    while (address.starts_with("0x")) {
        address.remove_prefix(2);
    }
    return address;
}

std::optional<std::string> submap_name(std::string_view name) {
    if (name.empty() || name == "default") {
        return std::nullopt;
    }
    return std::string(name);
}

} // namespace lunebar::services::compositor::hyprland
