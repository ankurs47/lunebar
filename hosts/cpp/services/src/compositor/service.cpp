#include "lunebar/services/compositor/service.hpp"

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/arguments.hpp"

#include <algorithm>
#include <format>

namespace lunebar::services::compositor {

using contract::Value;

namespace {

Value optional_text(const std::optional<std::string>& text) {
    return text ? Value(*text) : Value();
}

Value workspace_value(const Workspace& workspace) {
    return Value::object({{"id", Value(workspace.id)},
                          {"index", Value(static_cast<std::int64_t>(workspace.index))},
                          {"name", optional_text(workspace.name)},
                          {"output", optional_text(workspace.output)},
                          {"active", Value(workspace.active)},
                          {"focused", Value(workspace.focused)},
                          {"urgent", Value(workspace.urgent)}});
}

Value window_value(const Window& window) {
    return Value::object(
        {{"id", Value(window.id)},
         {"title", Value(window.title)},
         {"app_id", Value(window.app_id)},
         {"workspace", optional_text(window.workspace)},
         {"output", optional_text(window.output)},
         {"focused", Value(window.focused)},
         {"urgent", Value(window.urgent)},
         {"floating", Value(window.floating)},
         {"fullscreen", Value(window.fullscreen)},
         {"column", window.column ? Value(static_cast<std::int64_t>(*window.column)) : Value()}});
}

template <typename T, typename Convert>
Value list_value(const std::vector<T>& items, Convert convert) {
    contract::ValueArray values;
    for (const auto& item : items) {
        values.push_back(convert(item));
    }
    return Value::array(std::move(values));
}

template <typename T> Value focused_id(const std::vector<T>& items) {
    const auto found = std::ranges::find_if(items, [](const T& item) { return item.focused; });
    return found != items.end() ? Value(found->id) : Value();
}

// The fields' values in the table's order.
std::vector<Value> values_of(const Compositor& compositor) {
    const auto workspaces = compositor.workspaces();
    const auto windows = compositor.windows();
    const auto layouts = compositor.keyboard_layouts();
    return {Value(true),
            Value(std::string(compositor.name())),
            list_value(workspaces, workspace_value),
            list_value(windows, window_value),
            focused_id(workspaces),
            focused_id(windows),
            optional_text(layouts.current_name()),
            list_value(layouts.names, [](const std::string& name) { return Value(name); }),
            optional_text(compositor.mode()),
            Value(compositor.overview())};
}

// The command a method call names; ids are strings, as the lists give them.
Command command_of(std::string_view method, std::span<const Value> args) {
    const auto id = [&](std::size_t at) { return id_argument("compositor", method, args, at); };
    if (method == "focus_workspace") {
        return Command::focus_workspace(id(0));
    }
    if (method == "focus_window") {
        return Command::focus_window(id(0));
    }
    if (method == "close_window") {
        return Command::close_window(id(0));
    }
    if (method == "move_window") {
        return Command::move_window(id(0), id(1));
    }
    if (method == "set_keyboard_layout_index") {
        const auto index = !args.empty() ? args[0].as_i64() : std::nullopt;
        if (!index || *index < 0) {
            throw contract::HostError::invalid(
                "compositor: set_keyboard_layout_index: an index from 0");
        }
        return Command::set_keyboard_layout(static_cast<std::size_t>(*index));
    }
    if (method == "next_keyboard_layout") {
        return Command::of(Command::Kind::NextKeyboardLayout);
    }
    if (method == "toggle_overview") {
        return Command::of(Command::Kind::ToggleOverview);
    }
    if (method == "power_off_monitors") {
        return Command::of(Command::Kind::PowerOffMonitors);
    }
    if (method == "quit") {
        return Command::of(Command::Kind::Quit);
    }
    throw contract::HostError::invalid(std::format("compositor: no method '{}'", method));
}

} // namespace

std::shared_ptr<CompositorService> CompositorService::make(std::shared_ptr<Compositor> compositor) {
    const std::shared_ptr<CompositorService> service(new CompositorService(std::move(compositor)));
    service->published_ = Published::make_ready(contract::services::tables::kCompositor,
                                                values_of(*service->compositor_));
    service->compositor_->listen([weak = std::weak_ptr(service)] {
        if (const auto self = weak.lock()) {
            self->republish();
        }
    });
    return service;
}

void CompositorService::republish() {
    published_->publish(values_of(*compositor_));
    if (follower_) {
        follower_();
    }
}

Value CompositorService::call(std::string_view method, std::span<const Value> args) {
    const auto result = compositor_->run(command_of(method, args));
    if (!result) {
        throw contract::HostError::invalid(result.error());
    }
    return Value();
}

} // namespace lunebar::services::compositor
