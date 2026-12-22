#include "lunebar/ui/bar_window.hpp"

#include "lunebar/platform/logging.hpp"

#include <gtk4-layer-shell.h>

namespace lunebar::ui {

BarWindow::BarWindow(const BarWindowOptions& options) {
    set_title(options.name);
    add_css_class("lunebar");

    if (gtk_layer_is_supported() != 0) {
        GtkWindow* raw = gobj();
        gtk_layer_init_for_window(raw);
        gtk_layer_set_namespace(raw, options.namespace_name.c_str());
        gtk_layer_set_layer(raw, GTK_LAYER_SHELL_LAYER_TOP);
        gtk_layer_set_keyboard_mode(raw, GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
        gtk_layer_set_respect_close(raw, 1);

        gtk_layer_set_anchor(raw, GTK_LAYER_SHELL_EDGE_LEFT, 1);
        gtk_layer_set_anchor(raw, GTK_LAYER_SHELL_EDGE_RIGHT, 1);
        gtk_layer_set_anchor(raw, GTK_LAYER_SHELL_EDGE_TOP, options.bottom ? 0 : 1);
        gtk_layer_set_anchor(raw, GTK_LAYER_SHELL_EDGE_BOTTOM, options.bottom ? 1 : 0);

        gtk_layer_set_margin(raw, GTK_LAYER_SHELL_EDGE_TOP, options.margin[0]);
        gtk_layer_set_margin(raw, GTK_LAYER_SHELL_EDGE_RIGHT, options.margin[1]);
        gtk_layer_set_margin(raw, GTK_LAYER_SHELL_EDGE_BOTTOM, options.margin[2]);
        gtk_layer_set_margin(raw, GTK_LAYER_SHELL_EDGE_LEFT, options.margin[3]);

        if (options.exclusive) {
            gtk_layer_auto_exclusive_zone_enable(raw);
        } else {
            gtk_layer_set_exclusive_zone(raw, 0);
        }
    } else {
        platform::logger("ui")->warn("gtk4-layer-shell is not supported on this display");
    }

    set_default_size(-1, options.height > 0 ? options.height : 1);
    set_child(box_);
}

} // namespace lunebar::ui
