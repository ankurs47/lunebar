#include "lunebar/services/compositor/sway/messages.hpp"

#include "lunebar/core/error.hpp"

#include <nlohmann/json.hpp>

#include <format>

namespace lunebar::services::compositor::sway {

using Json = nlohmann::json;

namespace {

Json parsed(std::string_view reply, std::string_view what) {
    try {
        return Json::parse(reply);
    } catch (const Json::exception& error) {
        throw core::Error::failed(std::format("bad {}: {}", what, error.what()));
    }
}

std::optional<std::string> text_of(const Json& json, const char* key) {
    const auto found = json.find(key);
    if (found == json.end() || !found->is_string()) {
        return std::nullopt;
    }
    return found->get<std::string>();
}

bool flag_of(const Json& json, const char* key) {
    return json.value(key, false);
}

Node node_of(const Json& json) {
    Node node;
    node.id = json.at("id").get<std::uint64_t>();
    node.kind = json.at("type").get<std::string>();
    node.name = text_of(json, "name");
    node.app_id = text_of(json, "app_id");
    if (const auto pid = json.find("pid"); pid != json.end() && pid->is_number()) {
        node.pid = pid->get<std::int64_t>();
    }
    if (const auto properties = json.find("window_properties");
        properties != json.end() && properties->is_object()) {
        node.window_class = text_of(*properties, "class");
    }
    node.focused = flag_of(json, "focused");
    node.urgent = flag_of(json, "urgent");
    node.fullscreen_mode = json.value("fullscreen_mode", 0);
    for (const auto& child : json.value("nodes", Json::array())) {
        node.nodes.push_back(node_of(child));
    }
    for (const auto& child : json.value("floating_nodes", Json::array())) {
        node.floating_nodes.push_back(node_of(child));
    }
    return node;
}

WorkspaceInfo workspace_of(const Json& json) {
    return {.id = json.at("id").get<std::uint64_t>(),
            .name = json.at("name").get<std::string>(),
            .output = json.at("output").get<std::string>(),
            .focused = flag_of(json, "focused"),
            .visible = flag_of(json, "visible"),
            .urgent = flag_of(json, "urgent")};
}

Input input_of(const Json& json) {
    Input input;
    input.kind = json.at("type").get<std::string>();
    input.layout_names = json.value("xkb_layout_names", std::vector<std::string>());
    if (const auto index = json.find("xkb_active_layout_index");
        index != json.end() && index->is_number_unsigned()) {
        input.active_layout_index = index->get<std::size_t>();
    }
    return input;
}

// What `read` makes of the reply, or an error naming `what`.
template <typename Read> auto read_reply(std::string_view reply, std::string_view what, Read read) {
    const auto json = parsed(reply, what);
    try {
        return read(json);
    } catch (const Json::exception& error) {
        throw core::Error::failed(std::format("bad {}: {}", what, error.what()));
    }
}

template <typename Item, typename Read>
std::vector<Item> list_of(std::string_view reply, std::string_view what, Read read) {
    return read_reply(reply, what, [&](const Json& json) {
        std::vector<Item> items;
        items.reserve(json.size());
        for (const auto& each : json) {
            items.push_back(read(each));
        }
        return items;
    });
}

} // namespace

Snapshot Snapshot::parse(const std::vector<std::string>& replies) {
    if (replies.size() != kQueries.size()) {
        throw core::Error::failed(
            std::format("{} replies for {} queries", replies.size(), kQueries.size()));
    }
    Snapshot snapshot;
    snapshot.workspaces = list_of<WorkspaceInfo>(replies[0], "workspaces", workspace_of);
    snapshot.tree = read_reply(replies[1], "tree", node_of);
    snapshot.inputs = list_of<Input>(replies[2], "inputs", input_of);
    snapshot.mode = read_reply(replies[3], "binding state",
                               [](const Json& json) { return json.at("name").get<std::string>(); });
    return snapshot;
}

std::optional<Event> event_of(const Message& message) {
    if (message.kind == kModeEvent) {
        const auto json = Json::parse(message.payload, nullptr, false);
        if (json.is_object() && json.contains("change") && json.at("change").is_string()) {
            return event::Mode{json.at("change").get<std::string>()};
        }
        return event::Changed{};
    }
    if (message.kind == kWindowEvent) {
        const auto json = Json::parse(message.payload, nullptr, false);
        if (json.is_object() && text_of(json, "change") == "title" && json.contains("container")) {
            const auto& container = json.at("container");
            if (container.is_object() && container.contains("id") &&
                container.at("id").is_number_unsigned()) {
                return event::Title{container.at("id").get<std::uint64_t>(),
                                    text_of(container, "name").value_or("")};
            }
        }
        return event::Changed{};
    }
    if ((message.kind & kEvent) != 0) {
        return event::Changed{};
    }
    return std::nullopt;
}

std::expected<void, std::string> outcome(std::string_view reply) {
    try {
        for (const auto& each : read_reply(reply, "command reply", [](const Json& json) {
                 return json.get<std::vector<Json>>();
             })) {
            if (!flag_of(each, "success")) {
                return std::unexpected(text_of(each, "error").value_or("failed"));
            }
        }
    } catch (const core::Error& error) {
        return std::unexpected(error.what());
    }
    return {};
}

} // namespace lunebar::services::compositor::sway
