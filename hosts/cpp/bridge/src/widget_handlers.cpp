#include "widget_handlers.hpp"

#include "lunebar/contract/host_error.hpp"

#include "widget_resource.hpp"

#include <gtkmm/picture.h>

#include <format>

namespace lunebar::bridge {

using contract::HostError;
using contract::Value;

WidgetHandlers::WidgetHandlers(Bridge& bridge)
    : bridge_(bridge), properties_([this](std::uint32_t id) { return require(id); }),
      pictures_(bridge) {
}

GtkWidget* WidgetHandlers::find(std::uint32_t id) const {
    const auto* resource = bridge_.handles().get_as<WidgetResource>(id);
    return resource != nullptr ? resource->widget() : nullptr;
}

GtkWidget* WidgetHandlers::require(std::uint32_t id) const {
    if (auto* const widget = find(id)) {
        return widget;
    }
    throw HostError::invalid(std::format("no widget {}", id));
}

Gtk::Widget& WidgetHandlers::require_wrapper(std::uint32_t id) const {
    const auto* const resource = bridge_.handles().get_as<WidgetResource>(id);
    if (resource == nullptr) {
        throw HostError::invalid(std::format("no widget {}", id));
    }
    return resource->wrapper();
}

Value WidgetHandlers::widget(std::string type) {
    bridge_.require_running("widget");
    return {bridge_.handles().insert(std::make_unique<WidgetResource>(ui::make_widget(type)))};
}

Value WidgetHandlers::set(std::uint32_t widget, std::string property, const Value& value) {
    auto* const target = require(widget);
    // Decoding an image waits for the pool, never the main thread.
    if (auto* const picture = dynamic_cast<Gtk::Picture*>(&require_wrapper(widget));
        picture != nullptr && property == "file") {
        pictures_.set_file(widget, picture->gobj(), value);
        return {};
    }
    properties_.set(G_OBJECT(target), property, value);
    return {};
}

Value WidgetHandlers::get(std::uint32_t widget, std::string property) {
    auto* const found = find(widget);
    return found != nullptr ? properties_.get(G_OBJECT(found), property) : Value();
}

Value WidgetHandlers::classes(std::uint32_t widget, std::vector<std::string> add,
                              std::vector<std::string> remove) {
    auto& target = require_wrapper(widget);
    for (const auto& name : add) {
        target.add_css_class(name);
    }
    for (const auto& name : remove) {
        target.remove_css_class(name);
    }
    return {};
}

Value WidgetHandlers::place(std::uint32_t parent, std::uint32_t child, std::uint32_t after) {
    auto* const parent_widget = find(parent);
    auto* const child_widget = find(child);
    if (parent_widget == nullptr || child_widget == nullptr) {
        return {};
    }
    auto* const after_widget = after == 0 ? nullptr : find(after);
    if (after != 0 && after_widget == nullptr) {
        throw contract::HostError::invalid("place: `after` was freed");
    }
    ui::place(parent_widget, child_widget, after_widget);
    return {};
}

Value WidgetHandlers::remove(std::uint32_t /*parent*/, std::uint32_t child) {
    if (auto* const widget = find(child)) {
        ui::unparent(widget);
    }
    return {};
}

Value WidgetHandlers::inspect(std::uint32_t widget) {
    const auto& handles = bridge_.handles();
    return ui::inspect(require(widget), [&handles](GtkWidget* candidate) {
        return handles.find<WidgetResource>(
            [candidate](const WidgetResource& resource) { return resource.widget() == candidate; });
    });
}

Value WidgetHandlers::invoke(std::uint32_t widget, std::string method,
                             std::span<const Value> args) {
    ui::invoke_method(require(widget), method, args,
                      [this](std::uint32_t id) { return require(id); });
    return {};
}

Value WidgetHandlers::emit(std::uint32_t widget, std::string event, const Value& value) {
    ui::emit_event(require(widget), event, value);
    return {};
}

std::unique_ptr<contract::Resource>
WidgetHandlers::connect(std::uint32_t widget, std::string event,
                        contract::bindings::EventEmitter events) {
    // The sink is copied into GTK callbacks, which the emitter (move-only) cannot be.
    auto shared = std::make_shared<contract::bindings::EventEmitter>(std::move(events));
    auto connection = ui::connect_event(
        require(widget), event, [shared](Value value) { shared->emit("event", std::move(value)); });
    return std::make_unique<ConnectionResource>(std::move(connection));
}

} // namespace lunebar::bridge
