#include "icon_handlers.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/ui/icons.hpp"

#include "widget_resource.hpp"

#include <gtk/gtk.h>

#include <format>

namespace lunebar::bridge {

using contract::HostError;
using contract::Value;

namespace {

// `{ id, name, icon, actions: [{ id, name }] }`, or null for no such app.
Value entry_value(const std::optional<core::AppEntry>& entry) {
    if (!entry) {
        return Value();
    }
    contract::ValueArray actions;
    for (const auto& [id, name] : entry->actions) {
        actions.push_back(Value::object({{"id", Value(id)}, {"name", Value(name)}}));
    }
    return Value::object({{"id", Value(entry->id)},
                          {"name", Value(entry->name)},
                          {"icon", entry->icon ? Value(*entry->icon) : Value()},
                          {"actions", Value::array(std::move(actions))}});
}

std::string_view text_of(const Value& value) {
    if (const auto text = value.as_str()) {
        return *text;
    }
    throw HostError::invalid(
        std::format("argument 3: expected a string, got {}", std::string(value.kind())));
}

} // namespace

IconHandlers::IconHandlers(Bridge& bridge)
    : bridge_(bridge), overrides_(bridge.config_dir() / "icons") {
}

Gtk::Image& IconHandlers::image(std::uint32_t id) const {
    const auto* resource = bridge_.handles().get_as<WidgetResource>(id);
    if (resource == nullptr) {
        throw HostError::invalid(std::format("no widget {}", id));
    }
    auto* const image = dynamic_cast<Gtk::Image*>(&ui::wrapped(resource->widget()));
    if (image == nullptr) {
        throw HostError::invalid(
            std::format("{} isn't an image", G_OBJECT_TYPE_NAME(resource->widget())));
    }
    return *image;
}

Value IconHandlers::show_icon(std::uint32_t id, std::string kind, const Value& value) {
    bridge_.require_running("show_icon");
    Gtk::Image& target = image(id);
    waiting_.erase(id);
    ui::register_icons();
    if (kind == "none") {
        ui::show_nothing(target);
    } else if (kind == "theme") {
        ui::show_theme(target, text_of(value), overrides_);
    } else if (kind == "file") {
        ui::show_file(target, std::filesystem::path(text_of(value)));
    } else if (kind == "glyph") {
        const auto code = value.as_i64();
        if (!code) {
            throw HostError::invalid(std::format("argument 3: expected a whole number, got {}",
                                                 std::string(value.kind())));
        }
        ui::show_glyph(target, *code);
    } else if (kind == "app") {
        show_app(id, target, std::string(text_of(value)));
    } else {
        throw HostError::invalid(std::format("no kind '{}'", kind));
    }
    return Value();
}

// The app's icon at once if the apps have been read; else the generic one until they are.
void IconHandlers::show_app(std::uint32_t id, Gtk::Image& target, std::string app_id) {
    if (const auto known = bridge_.apps().lookup_now(app_id)) {
        ui::show_app(target, *known, app_id, overrides_);
        return;
    }
    ui::show_theme(target, core::kAppGenericIcon, overrides_);
    waiting_[id] = app_id;
    scope_.spawn(show_app_when_read(id, std::move(app_id), scope_.stop_token()),
                 [](const core::Error& error) {
                     core::log_warn("icons", "looking up an app: {}", error.what());
                 });
}

core::Task<void> IconHandlers::show_app_when_read(std::uint32_t id, std::string app_id,
                                                  std::stop_token stop) {
    std::optional<core::AppEntry> entry;
    try {
        entry = co_await bridge_.apps().lookup(app_id, stop);
    } catch (const core::Error&) {
        // A failed read ends the wait: nothing will fill this image, and a stale entry would
        // outlive the widget.
        if (const auto stale = waiting_.find(id);
            stale != waiting_.end() && stale->second == app_id) {
            waiting_.erase(stale);
        }
        throw;
    }
    const auto waiting = waiting_.find(id);
    if (waiting == waiting_.end() || waiting->second != app_id) {
        co_return;
    }
    waiting_.erase(waiting);
    const auto* resource = bridge_.handles().get_as<WidgetResource>(id);
    if (resource != nullptr) {
        if (auto* const image = dynamic_cast<Gtk::Image*>(&ui::wrapped(resource->widget()))) {
            ui::show_app(*image, entry, app_id, overrides_);
        }
    }
}

Value IconHandlers::glyph_covered(std::uint32_t codepoint) {
    return Value(ui::glyph_covers(codepoint));
}

Value IconHandlers::app_launch(std::string id, std::optional<std::string> action) {
    bridge_.require_running("app_launch");
    try {
        bridge_.launcher().launch(id,
                                  action ? std::optional<std::string_view>(*action) : std::nullopt);
    } catch (const core::Error& error) {
        throw HostError::failed(error.what());
    }
    return Value();
}

core::Task<Value> IconHandlers::app_lookup(std::string app_id, std::stop_token stop) {
    co_return entry_value(co_await bridge_.apps().lookup(std::move(app_id), std::move(stop)));
}

} // namespace lunebar::bridge
