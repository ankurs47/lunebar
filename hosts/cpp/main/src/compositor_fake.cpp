#include "compositor_fake.hpp"

#include "lunebar/services/compositor/service.hpp"

#include "fake_fields.hpp"

namespace lunebar::app {

using contract::Value;
using namespace services::compositor;

namespace {

bool flag(const Value& value, std::string_view key) {
    return value.get(key).as_bool().value_or(false);
}

Workspace workspace_of(const Value& value) {
    Workspace workspace;
    workspace.id = text(value, "id").value_or("");
    workspace.index = static_cast<std::uint32_t>(value.get("index").as_i64().value_or(1));
    workspace.name = text(value, "name");
    workspace.output = text(value, "output");
    workspace.active = flag(value, "active");
    workspace.focused = flag(value, "focused");
    workspace.urgent = flag(value, "urgent");
    return workspace;
}

Window window_of(const Value& value) {
    Window window;
    window.id = text(value, "id").value_or("");
    window.title = text(value, "title").value_or("");
    window.app_id = text(value, "app_id").value_or("");
    window.workspace = text(value, "workspace");
    window.output = text(value, "output");
    window.focused = flag(value, "focused");
    window.urgent = flag(value, "urgent");
    window.floating = flag(value, "floating");
    window.fullscreen = flag(value, "fullscreen");
    if (const auto column = value.get("column").as_i64()) {
        window.column = static_cast<std::uint32_t>(*column);
    }
    return window;
}

services::Caps caps_of(const Value& snapshot) {
    services::Caps caps;
    for (const auto& name : texts(snapshot, "caps")) {
        if (const auto cap = services::cap_named(name)) {
            caps = caps.with(*cap);
        }
    }
    return caps;
}

} // namespace

std::vector<Workspace> fake_workspaces_of(const Value& snapshot) {
    std::vector<Workspace> workspaces;
    for (const auto& item : snapshot.get("workspaces").items()) {
        workspaces.push_back(workspace_of(item));
    }
    return workspaces;
}

std::vector<Window> fake_windows_of(const Value& snapshot) {
    std::vector<Window> windows;
    for (const auto& item : snapshot.get("windows").items()) {
        windows.push_back(window_of(item));
    }
    return windows;
}

void CompositorFake::set(const Value& snapshot) {
    const auto caps = caps_of(snapshot);
    registry_.typed<CompositorService>("compositor")
        ->compositor()
        .fake(fake_, caps, fake_workspaces_of(snapshot), fake_windows_of(snapshot));
    registry_.set_caps(caps);
}

Value CompositorFake::take_requests() {
    contract::ValueArray requests;
    for (const auto& command : fake_->take_commands()) {
        requests.emplace_back(command.describe());
    }
    return Value::array(std::move(requests));
}

} // namespace lunebar::app
