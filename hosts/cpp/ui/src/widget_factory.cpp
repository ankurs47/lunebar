#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/widgets.hpp"

#include <gtk/gtk.h>
#include <gtkmm/widget.h>

#include <array>
#include <format>
#include <utility>

namespace lunebar::ui {

using contract::HostError;

namespace {

// The C constructors, on purpose: a gtkmm constructor (`Gtk::Label()`) registers a derived GType,
// `gtkmm__GtkLabel`, which would show in `inspect`, in errors and to CSS type selectors. A widget
// made here is wrapped by gtkmm when something asks for its wrapper.
struct Primitive {
    std::string_view name;
    GtkWidget* (*make)();
};

constexpr std::array kPrimitives = std::to_array<Primitive>({
    {"box", [] { return gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0); }},
    {"center_box", [] { return gtk_center_box_new(); }},
    {"label", [] { return gtk_label_new(nullptr); }},
    {"button", [] { return gtk_button_new(); }},
    {"image", [] { return gtk_image_new(); }},
    {"picture", [] { return gtk_picture_new(); }},
    {"popover", [] { return gtk_popover_new(); }},
    {"scroll", [] { return gtk_scrolled_window_new(); }},
    {"grid", [] { return gtk_grid_new(); }},
    {"flow", [] { return gtk_flow_box_new(); }},
    {"overlay", [] { return gtk_overlay_new(); }},
    {"stack", [] { return gtk_stack_new(); }},
    {"revealer", [] { return gtk_revealer_new(); }},
    {"separator", [] { return gtk_separator_new(GTK_ORIENTATION_HORIZONTAL); }},
    {"level_bar", [] { return gtk_level_bar_new(); }},
    {"spinner", [] { return gtk_spinner_new(); }},
    {"scale", [] { return gtk_scale_new(GTK_ORIENTATION_HORIZONTAL, nullptr); }},
    {"switch", [] { return gtk_switch_new(); }},
});

} // namespace

Gtk::Widget& wrapped(GtkWidget* widget) {
    auto* const wrapper = Glib::wrap(widget);
    if (wrapper == nullptr) {
        throw HostError::failed("gtkmm is not initialized");
    }
    return *wrapper;
}

GtkWidget* make_widget(std::string_view type) {
    // GTK aborts when asked for a widget before it starts (no display, as in `--test` on CI).
    if (gtk_is_initialized() == 0) {
        throw HostError::failed("no display: GTK hasn't started");
    }
    for (const auto& [name, make] : kPrimitives) {
        if (name == type) {
            return g_object_ref_sink(make());
        }
    }
    throw HostError::invalid(std::format("no widget type '{}'", type));
}

} // namespace lunebar::ui
