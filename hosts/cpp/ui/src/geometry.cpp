#include "lunebar/ui/widgets.hpp"

#include <gtk/gtk.h>

namespace lunebar::ui {

using contract::Value;

namespace {

// The height of the monitor `root`'s surface is on; unknown (null) before it has one.
Value monitor_height(GtkWidget* widget, GtkWidget* root) {
    GdkSurface* const surface = gtk_native_get_surface(GTK_NATIVE(root));
    GdkMonitor* const monitor =
        surface != nullptr
            ? gdk_display_get_monitor_at_surface(gtk_widget_get_display(widget), surface)
            : nullptr;
    if (monitor == nullptr) {
        return {};
    }
    GdkRectangle area;
    gdk_monitor_get_geometry(monitor, &area);
    return {static_cast<std::int64_t>(area.height)};
}

} // namespace

Value geometry(Gtk::Widget& widget) {
    GtkWidget* const target = widget.gobj();
    GtkRoot* const root =
        gtk_widget_get_mapped(target) != FALSE ? gtk_widget_get_root(target) : nullptr;
    graphene_rect_t bounds;
    if (root == nullptr || gtk_widget_compute_bounds(target, GTK_WIDGET(root), &bounds) == FALSE) {
        return {};
    }
    return Value::object(
        {{"x", Value(static_cast<double>(graphene_rect_get_x(&bounds)))},
         {"width", Value(static_cast<double>(graphene_rect_get_width(&bounds)))},
         {"window_width", Value(static_cast<std::int64_t>(gtk_widget_get_width(GTK_WIDGET(root))))},
         {"window_height",
          Value(static_cast<std::int64_t>(gtk_widget_get_height(GTK_WIDGET(root))))},
         {"monitor_height", monitor_height(target, GTK_WIDGET(root))}});
}

} // namespace lunebar::ui
