#include "lunebar/services/compositor/hyprland/state.hpp"

#include <algorithm>
#include <cstdlib>
#include <ranges>
#include <tuple>

namespace lunebar::services::compositor::hyprland {

namespace {

template <typename... Handlers> struct Overloaded : Handlers... {
    using Handlers::operator()...;
};

std::vector<std::string> split_layouts(std::string_view layouts) {
    std::vector<std::string> names;
    for (const auto part : std::views::split(layouts, ',')) {
        auto name = std::string_view(part);
        const auto first = name.find_first_not_of(" \t");
        const auto last = name.find_last_not_of(" \t");
        names.emplace_back(first == std::string_view::npos ? std::string_view()
                                                           : name.substr(first, last - first + 1));
    }
    return names;
}

} // namespace

bool State::apply(const Event& event) {
    std::visit(Overloaded{
                   [&](const event::Title& title) {
                       if (auto* const found = client(title.id)) {
                           found->title = title.title;
                       }
                   },
                   [&](const event::Focus& focus) {
                       if (focus.id) {
                           urgent_.erase(*focus.id);
                       }
                       if (snapshot_) {
                           snapshot_->active = focus.id;
                       }
                   },
                   [&](const event::Urgent& urgent) { urgent_.insert(urgent.id); },
                   [&](const event::Closed& closed) {
                       urgent_.erase(closed.id);
                       if (auto* const found = client(closed.id)) {
                           found->mapped = false;
                       }
                   },
                   [&](const event::Submap& submap) {
                       if (snapshot_) {
                           snapshot_->submap = submap.name;
                       }
                   },
                   [](const event::Stale&) {},
               },
               event);
    // Without a snapshot there's nothing to apply it to: it makes the first one stale.
    return !std::holds_alternative<event::Stale>(event) && ready();
}

std::vector<Workspace> State::workspaces() const {
    if (!snapshot_) {
        return {};
    }
    std::vector<const WorkspaceInfo*> listed;
    for (const auto& info : snapshot_->workspaces) {
        if (!info.special()) {
            listed.push_back(&info);
        }
    }
    std::ranges::sort(listed, [](const WorkspaceInfo* left, const WorkspaceInfo* right) {
        return std::tuple(left->monitor, left->id < 0, std::abs(left->id)) <
               std::tuple(right->monitor, right->id < 0, std::abs(right->id));
    });
    std::vector<Workspace> items;
    items.reserve(listed.size());
    for (const auto* const info : listed) {
        const auto follows = !items.empty() && items.back().output == info->monitor;
        items.push_back(workspace_item(*snapshot_, *info, follows ? items.back().index + 1 : 1));
    }
    return items;
}

std::vector<Window> State::windows() const {
    std::vector<Window> items;
    if (!snapshot_) {
        return items;
    }
    for (const auto& each : snapshot_->clients) {
        if (each.mapped && !each.hidden) {
            items.push_back(window_item(*snapshot_, each));
        }
    }
    return items;
}

KeyboardLayouts State::keyboard_layouts() const {
    if (!snapshot_ || !snapshot_->keyboard || snapshot_->keyboard->layout.empty()) {
        return {};
    }
    KeyboardLayouts layouts;
    layouts.names = split_layouts(snapshot_->keyboard->layout);
    layouts.current = snapshot_->keyboard->active_layout_index;
    return layouts;
}

std::optional<std::string> State::submap() const {
    return snapshot_ ? snapshot_->submap : std::nullopt;
}

Workspace State::workspace_item(const Snapshot& snapshot, const WorkspaceInfo& info,
                                std::uint32_t index) const {
    const auto monitor = std::ranges::find(snapshot.monitors, info.monitor, &Monitor::name);
    const auto known = monitor != snapshot.monitors.end();
    const auto active = known && monitor->active_workspace == info.id;
    Workspace item;
    item.id = std::to_string(info.id);
    item.index = index;
    // Its number unless it's given a name: what Hyprland users know it by, where the index is only
    // its place among the output's current workspaces.
    item.name = info.name;
    item.output = info.monitor;
    item.active = active;
    item.focused = active && monitor->focused;
    item.urgent = std::ranges::any_of(snapshot.clients, [&](const Client& each) {
        return each.workspace == info.id && urgent(each);
    });
    return item;
}

Window State::window_item(const Snapshot& snapshot, const Client& client) const {
    const auto window = std::string(id(client.address));
    const auto monitor = std::ranges::find(snapshot.monitors, client.monitor, &Monitor::id);
    Window item;
    item.id = window;
    item.title = client.title;
    item.app_id = client.app_class;
    item.workspace = std::to_string(client.workspace);
    if (monitor != snapshot.monitors.end()) {
        item.output = monitor->name;
    }
    item.focused = snapshot.active == window;
    item.urgent = urgent(client);
    item.floating = client.floating;
    item.fullscreen = client.fullscreen();
    return item;
}

bool State::urgent(const Client& client) const {
    return urgent_.contains(id(client.address));
}

Client* State::client(std::string_view window) {
    if (!snapshot_) {
        return nullptr;
    }
    const auto found = std::ranges::find_if(
        snapshot_->clients, [&](const Client& each) { return id(each.address) == window; });
    return found != snapshot_->clients.end() ? &*found : nullptr;
}

} // namespace lunebar::services::compositor::hyprland
