#include "lunebar/ui/bars.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/widgets.hpp"

#include <gtk/gtk.h>
#include <gtk4-layer-shell.h>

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

std::vector<GdkMonitor*> monitors() {
    std::vector<GdkMonitor*> found;
    GdkDisplay* display = gdk_display_get_default();
    if (display == nullptr) {
        return found;
    }
    GListModel* list = gdk_display_get_monitors(display);
    for (guint i = 0; i < g_list_model_get_n_items(list); ++i) {
        auto* monitor = GDK_MONITOR(g_list_model_get_item(list, i));
        found.push_back(monitor);
        g_object_unref(monitor); // the list keeps it
    }
    return found;
}

std::string text(const char* field) {
    return field != nullptr ? field : "";
}

Value fields_of(GdkMonitor* monitor) {
    return Value::object({{"connector", Value(text(gdk_monitor_get_connector(monitor)))},
                          {"make", Value(text(gdk_monitor_get_manufacturer(monitor)))},
                          {"model", Value(text(gdk_monitor_get_model(monitor)))},
                          {"description", Value(text(gdk_monitor_get_description(monitor)))}});
}

void place_on_layer(GtkWindow* window, const core::WindowOptions& options, GdkMonitor* monitor) {
    gtk_layer_init_for_window(window);
    gtk_layer_set_namespace(window, options.namespace_name.c_str());
    gtk_layer_set_monitor(window, monitor);
    gtk_layer_set_layer(window, shell_layer(options.layer));
    gtk_layer_set_keyboard_mode(window, GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    // Report a closed surface instead of letting gtk-layer-shell remap it on another output.
    gtk_layer_set_respect_close(window, true);
}

void anchor_to_edges(GtkWindow* window, const core::WindowOptions& options) {
    gtk_layer_set_anchor(
        window, options.bottom ? GTK_LAYER_SHELL_EDGE_BOTTOM : GTK_LAYER_SHELL_EDGE_TOP, true);
    gtk_layer_set_anchor(window, GTK_LAYER_SHELL_EDGE_LEFT, true);
    gtk_layer_set_anchor(window, GTK_LAYER_SHELL_EDGE_RIGHT, true);
    constexpr std::array edges{GTK_LAYER_SHELL_EDGE_TOP, GTK_LAYER_SHELL_EDGE_RIGHT,
                               GTK_LAYER_SHELL_EDGE_BOTTOM, GTK_LAYER_SHELL_EDGE_LEFT};
    for (std::size_t i = 0; i < edges.size(); ++i) {
        gtk_layer_set_margin(window, edges[i], options.margin[i]);
    }
}

// The zone covers both vertical margins: the compositor adds the anchored edge's,
// gtk-layer-shell's automatic zone the far edge's.
void reserve_space(GtkWindow* window, const core::WindowOptions& options) {
    if (options.exclusive) {
        gtk_layer_auto_exclusive_zone_enable(window);
    } else {
        gtk_layer_set_exclusive_zone(window, 0);
    }
}

void size_and_classes(GtkWindow* window, const core::WindowOptions& options) {
    // Without a height, 1 rather than GTK's 200 px default, so the window takes its content's
    // minimum height: whatever CSS gives it.
    gtk_window_set_default_size(window, -1, options.height > 0 ? options.height : 1);
    // Added to the classes GTK gives a window, not assigned over them: replacing them left a bar
    // unmapped after its output was replugged on Sway.
    for (const auto& css_class : options.classes) {
        gtk_widget_add_css_class(GTK_WIDGET(window), css_class.c_str());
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
    for (auto* monitor : monitors()) {
        if (gdk_monitor_get_connector(monitor) != nullptr) {
            outputs.push_back(fields_of(monitor));
        }
    }
    return Value::array(std::move(outputs));
}

GdkMonitor* find_monitor(std::string_view connector) {
    const auto all = monitors();
    const auto found = std::ranges::find_if(all, [connector](GdkMonitor* monitor) {
        // A monitor with no connector never matches, not even the empty name.
        const char* name = gdk_monitor_get_connector(monitor);
        return name != nullptr && name == connector;
    });
    return found == all.end() ? nullptr : *found;
}

Value describe_output(std::string_view connector) {
    if (auto* monitor = find_monitor(connector)) {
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

BarWindow::BarWindow(GtkApplication* app, const core::Placement& placement, GdkMonitor* monitor)
    : window_(app != nullptr ? GTK_WINDOW(gtk_application_window_new(app))
                             : GTK_WINDOW(gtk_window_new())),
      output_(placement.output), options_(placement.window) {
    // GTK's toplevel list holds the window's only reference: a close the compositor asks for
    // destroys it, and the pointer would dangle. This one keeps it valid until the destructor.
    g_object_ref(window_);
    place_on_layer(window_, options_, monitor);
    anchor_to_edges(window_, options_);
    reserve_space(window_, options_);
    size_and_classes(window_, options_);
}

BarWindow::~BarWindow() {
    gtk_window_set_child(window_, nullptr);
    gtk_window_destroy(window_);
    g_object_unref(window_);
}

bool BarWindow::shown() const {
    return gtk_widget_get_visible(GTK_WIDGET(window_)) != 0;
}

void BarWindow::show(bool wanted) {
    if (wanted == shown()) {
        return;
    }
    if (wanted) {
        gtk_window_present(window_);
    } else {
        gtk_widget_set_visible(GTK_WIDGET(window_), false);
    }
}

void BarWindow::set_content(GtkWidget* widget) {
    if (widget != nullptr && gtk_window_get_child(window_) == widget) {
        return;
    }
    if (widget != nullptr) {
        unparent(widget);
    }
    gtk_window_set_child(window_, widget);
    has_content_ = widget != nullptr;
}

} // namespace lunebar::ui
