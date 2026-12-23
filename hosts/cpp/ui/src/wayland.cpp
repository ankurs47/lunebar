#include "lunebar/ui/wayland.hpp"

#include <gdk/wayland/gdkwayland.h>
#include <gdkmm/display.h>
#include <gdkmm/monitor.h>
#include <giomm/listmodel.h>
#include <gtk4-layer-shell.h>

#include <wayland-client.h>

namespace lunebar::ui {

std::map<std::uint32_t, std::string> wayland_connectors() {
    std::map<std::uint32_t, std::string> connectors;
    const auto display = Gdk::Display::get_default();
    if (!display) {
        return connectors;
    }
    const auto list = display->get_monitors();
    for (guint i = 0; i < list->get_n_items(); ++i) {
        const auto monitor = list->get_typed_object<Gdk::Monitor>(i);
        const std::string connector = monitor->get_connector();
        if (connector.empty() || GDK_IS_WAYLAND_MONITOR(monitor->gobj()) == FALSE) {
            continue;
        }
        auto* const output = gdk_wayland_monitor_get_wl_output(monitor->gobj());
        if (output != nullptr) {
            connectors[wl_proxy_get_id(reinterpret_cast<wl_proxy*>(output))] = connector;
        }
    }
    return connectors;
}

wl_display* wayland_display() {
    const auto display = Gdk::Display::get_default();
    if (!display || GDK_IS_WAYLAND_DISPLAY(display->gobj()) == FALSE) {
        return nullptr;
    }
    return gdk_wayland_display_get_wl_display(display->gobj());
}

bool layer_shell_supported() {
    return gtk_layer_is_supported() != FALSE;
}

} // namespace lunebar::ui
