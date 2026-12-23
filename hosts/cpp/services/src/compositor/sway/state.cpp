#include "lunebar/services/compositor/sway/state.hpp"

#include <algorithm>
#include <map>
#include <ranges>

namespace lunebar::services::compositor::sway {

namespace {

Node* find(Node& node, std::uint64_t id) {
    if (node.id == id) {
        return &node;
    }
    for (auto* children : {&node.nodes, &node.floating_nodes}) {
        for (auto& child : *children) {
            if (auto* found = find(child, id)) {
                return found;
            }
        }
    }
    return nullptr;
}

// Where the windows being collected are.
struct Place {
    const Node& output;
    const Node& workspace;

    [[nodiscard]] Window window(const Node& node, bool floating) const {
        Window window;
        window.id = std::to_string(node.id);
        window.title = node.name.value_or("");
        window.app_id = node.app_id.value_or(node.window_class.value_or(""));
        window.workspace = std::to_string(workspace.id);
        window.output = output.name;
        window.focused = node.focused;
        window.urgent = node.urgent;
        window.floating = floating;
        window.fullscreen = node.fullscreen_mode != 0;
        return window;
    }

    // The windows under `node`; anything under a floating container floats.
    void collect(const Node& node, bool floating, std::vector<Window>& windows) const {
        if (node.pid) {
            windows.push_back(window(node, floating));
            return;
        }
        for (const auto& child : node.nodes) {
            collect(child, floating, windows);
        }
        for (const auto& child : node.floating_nodes) {
            collect(child, true, windows);
        }
    }
};

} // namespace

bool State::apply(const Event& event) {
    if (!snapshot_) {
        return false;
    }
    if (const auto* mode = std::get_if<event::Mode>(&event)) {
        snapshot_->mode = mode->name;
        return true;
    }
    if (const auto* title = std::get_if<event::Title>(&event)) {
        auto* node = find(snapshot_->tree, title->id);
        if (node != nullptr) {
            node->name = title->title;
        }
        return node != nullptr;
    }
    return false;
}

std::vector<Workspace> State::workspaces() const {
    std::vector<Workspace> items;
    if (!snapshot_) {
        return items;
    }
    std::map<std::string, std::uint32_t> counts;
    items.reserve(snapshot_->workspaces.size());
    for (const auto& info : snapshot_->workspaces) {
        Workspace workspace;
        workspace.id = std::to_string(info.id);
        workspace.index = ++counts[info.output];
        workspace.name = info.name;
        workspace.output = info.output;
        workspace.active = info.visible;
        workspace.focused = info.focused;
        workspace.urgent = info.urgent;
        items.push_back(std::move(workspace));
    }
    return items;
}

std::vector<Window> State::windows() const {
    std::vector<Window> windows;
    if (!snapshot_) {
        return windows;
    }
    const auto is_output = [](const Node& node) {
        return node.kind == "output" && node.name != "__i3";
    };
    for (const auto& output : snapshot_->tree.nodes | std::views::filter(is_output)) {
        for (const auto& workspace : output.nodes) {
            if (workspace.kind != "workspace") {
                continue;
            }
            const Place place{output, workspace};
            for (const auto& node : workspace.nodes) {
                place.collect(node, false, windows);
            }
            for (const auto& node : workspace.floating_nodes) {
                place.collect(node, true, windows);
            }
        }
    }
    return windows;
}

KeyboardLayouts State::keyboard_layouts() const {
    if (!snapshot_) {
        return {};
    }
    const auto keyboard = std::ranges::find_if(snapshot_->inputs, [](const Input& input) {
        return input.kind == "keyboard" && !input.layout_names.empty();
    });
    if (keyboard == snapshot_->inputs.end()) {
        return {};
    }
    return {.names = keyboard->layout_names, .current = keyboard->active_layout_index};
}

std::optional<std::string> State::mode() const {
    if (!snapshot_ || snapshot_->mode == "default") {
        return std::nullopt;
    }
    return snapshot_->mode;
}

std::optional<std::string> State::workspace_name(const std::string& id) const {
    if (!snapshot_) {
        return std::nullopt;
    }
    const auto found = std::ranges::find_if(snapshot_->workspaces, [&](const WorkspaceInfo& info) {
        return std::to_string(info.id) == id;
    });
    if (found == snapshot_->workspaces.end()) {
        return std::nullopt;
    }
    return found->name;
}

} // namespace lunebar::services::compositor::sway
