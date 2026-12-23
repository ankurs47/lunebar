#include "lunebar/ui/bars.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/widgets.hpp"

#include <gtk4-layer-shell.h>
#include <gtkmm/applicationwindow.h>

#include <algorithm>
#include <format>

namespace lunebar::ui {

using contract::HostError;
using contract::Value;

namespace {

std::string text_of(const Value& value, const char* what) {
    if (const auto text = value.as_str()) {
        return std::string(*text);
    }
    throw HostError::invalid(what);
}

int int_of(const Value& value) {
    const auto number = value.as_i64();
    return number && *number >= INT32_MIN && *number <= INT32_MAX ? static_cast<int>(*number) : 0;
}

core::BarLayer layer_of(const Value& value) {
    const auto name = value.as_str().value_or("");
    if (name == "background") {
        return core::BarLayer::Background;
    }
    if (name == "bottom") {
        return core::BarLayer::Bottom;
    }
    return name == "overlay" ? core::BarLayer::Overlay : core::BarLayer::Top;
}

GtkLayerShellLayer shell_layer(core::BarLayer layer) {
    switch (layer) {
    case core::BarLayer::Background:
        return GTK_LAYER_SHELL_LAYER_BACKGROUND;
    case core::BarLayer::Bottom:
        return GTK_LAYER_SHELL_LAYER_BOTTOM;
    case core::BarLayer::Overlay:
        return GTK_LAYER_SHELL_LAYER_OVERLAY;
    case core::BarLayer::Top:
        break;
    }
    return GTK_LAYER_SHELL_LAYER_TOP;
}

std::vector<std::string> strings_of(const Value& value) {
    std::vector<std::string> out;
    for (const auto& item : value.items()) {
        if (const auto text = item.as_str()) {
            out.emplace_back(*text);
        }
    }
    return out;
}

std::vector<Glib::RefPtr<Gdk::Monitor>> monitors() {
    std::vector<Glib::RefPtr<Gdk::Monitor>> found;
    const auto display = Gdk::Display::get_default();
    if (!display) {
        return found;
    }
    const auto list = display->get_monitors();
    for (guint i = 0; i < list->get_n_items(); ++i) {
        found.push_back(list->get_typed_object<Gdk::Monitor>(i));
    }
    return found;
}

Value fields_of(const Glib::RefPtr<Gdk::Monitor>& monitor) {
    return Value::object({{"connector", Value(std::string(monitor->get_connector()))},
                          {"make", Value(std::string(monitor->get_manufacturer()))},
                          {"model", Value(std::string(monitor->get_model()))},
                          {"description", Value(std::string(monitor->get_description()))}});
}

// gtk4-layer-shell has no gtkmm binding: its calls take the C windows.
void place_on_layer(Gtk::Window& window, const core::WindowOptions& options,
                    const Glib::RefPtr<Gdk::Monitor>& monitor) {
    auto* const c_window = window.gobj();
    gtk_layer_init_for_window(c_window);
    gtk_layer_set_namespace(c_window, options.namespace_name.c_str());
    // No monitor: the compositor chooses.
    gtk_layer_set_monitor(c_window, monitor ? monitor->gobj() : nullptr);
    gtk_layer_set_layer(c_window, shell_layer(options.layer));
    gtk_layer_set_keyboard_mode(c_window, GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    // Report a closed surface instead of letting gtk-layer-shell remap it on another output.
    gtk_layer_set_respect_close(c_window, true);
}

void anchor_to_edges(Gtk::Window& window, const core::WindowOptions& options) {
    auto* const c_window = window.gobj();
    gtk_layer_set_anchor(
        c_window, options.bottom ? GTK_LAYER_SHELL_EDGE_BOTTOM : GTK_LAYER_SHELL_EDGE_TOP, true);
    gtk_layer_set_anchor(c_window, GTK_LAYER_SHELL_EDGE_LEFT, true);
    gtk_layer_set_anchor(c_window, GTK_LAYER_SHELL_EDGE_RIGHT, true);
    constexpr std::array edges{GTK_LAYER_SHELL_EDGE_TOP, GTK_LAYER_SHELL_EDGE_RIGHT,
                               GTK_LAYER_SHELL_EDGE_BOTTOM, GTK_LAYER_SHELL_EDGE_LEFT};
    for (std::size_t i = 0; i < edges.size(); ++i) {
        gtk_layer_set_margin(c_window, edges[i], options.margin[i]);
    }
}

// The zone covers both vertical margins: the compositor adds the anchored edge's,
// gtk-layer-shell's automatic zone the far edge's.
void reserve_space(Gtk::Window& window, const core::WindowOptions& options) {
    if (options.exclusive) {
        gtk_layer_auto_exclusive_zone_enable(window.gobj());
    } else {
        gtk_layer_set_exclusive_zone(window.gobj(), 0);
    }
}

void size_and_classes(Gtk::Window& window, const core::WindowOptions& options) {
    // Without a height, 1 rather than GTK's 200 px default, so the window takes its content's
    // minimum height: whatever CSS gives it.
    window.set_default_size(-1, options.height > 0 ? options.height : 1);
    // Added to the classes GTK gives a window, not assigned over them: replacing them left a bar
    // unmapped after its output was replugged on Sway.
    for (const auto& css_class : options.classes) {
        window.add_css_class(css_class);
    }
}

} // namespace

core::Placement placement_from_value(const Value& value) {
    const Value& window = value.get("window");
    const Value& margin = window.get("margin");
    core::WindowOptions options;
    options.name = text_of(window.get("name"), "a window has no name");
    options.bottom = window.get("position").as_str() == "bottom";
    options.layer = layer_of(window.get("layer"));
    options.height = int_of(window.get("height"));
    options.exclusive = window.get("exclusive").as_bool().value_or(true);
    options.namespace_name = std::string(window.get("namespace").as_str().value_or("lunebar"));
    options.classes = strings_of(window.get("classes"));
    options.margin = {int_of(margin.get("top")), int_of(margin.get("right")),
                      int_of(margin.get("bottom")), int_of(margin.get("left"))};
    options.hide_on_fullscreen = window.get("hide_on_fullscreen").as_bool().value_or(false);
    return {.key = text_of(value.get("key"), "a placement has no key"),
            .output = text_of(value.get("output"), "a placement has no output"),
            .window = std::move(options)};
}

Value describe_outputs() {
    contract::ValueArray outputs;
    for (const auto& monitor : monitors()) {
        if (!monitor->get_connector().empty()) {
            outputs.push_back(fields_of(monitor));
        }
    }
    return Value::array(std::move(outputs));
}

Glib::RefPtr<Gdk::Monitor> find_monitor(std::string_view connector) {
    const auto all = monitors();
    const auto found = std::ranges::find_if(all, [connector](const auto& monitor) {
        // A monitor with no connector never matches, not even the empty name.
        const std::string name = monitor->get_connector();
        return !name.empty() && name == connector;
    });
    return found == all.end() ? nullptr : *found;
}

Value describe_output(std::string_view connector) {
    if (const auto monitor = find_monitor(connector)) {
        return fields_of(monitor);
    }
    return Value::object({{"connector", Value(std::string(connector))}});
}

std::string output_label(const Value& output) {
    const auto get = [&output](const char* key) {
        return std::string(output.get(key).as_str().value_or(""));
    };
    std::string name = get("make") + " " + get("model");
    name.erase(0, name.find_first_not_of(' '));
    name.erase(name.find_last_not_of(' ') + 1);
    return name.empty() ? get("connector") : std::format("{} ({})", get("connector"), name);
}

BarWindow::BarWindow(const Glib::RefPtr<Gtk::Application>& app, const core::Placement& placement,
                     const Glib::RefPtr<Gdk::Monitor>& monitor)
    : window_(app ? std::make_unique<Gtk::ApplicationWindow>(app)
                  : std::make_unique<Gtk::Window>()),
      output_(placement.output), options_(placement.window) {
    place_on_layer(*window_, options_, monitor);
    anchor_to_edges(*window_, options_);
    reserve_space(*window_, options_);
    size_and_classes(*window_, options_);
}

BarWindow::~BarWindow() {
    window_->unset_child();
}

bool BarWindow::shown() const {
    return window_->get_visible();
}

void BarWindow::show(bool wanted) {
    if (wanted == shown()) {
        return;
    }
    if (wanted) {
        window_->present();
    } else {
        window_->set_visible(false);
    }
}

void BarWindow::set_content(GtkWidget* widget) {
    auto* const content = widget != nullptr ? Glib::wrap(widget) : nullptr;
    if (content != nullptr && window_->get_child() == content) {
        return;
    }
    if (widget != nullptr) {
        unparent(widget);
        window_->set_child(*content);
    } else {
        window_->unset_child();
    }
    has_content_ = widget != nullptr;
}

} // namespace lunebar::ui
