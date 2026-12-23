#pragma once

#include "lunebar/contract/host_error.hpp"

#include <gtkmm/widget.h>

namespace lunebar::ui {

/// The gtkmm wrapper of a widget; fails, rather than crashing, when gtkmm was never initialized
/// (`Glib::wrap` gives null then).
inline Gtk::Widget& wrapped(GtkWidget* widget) {
    auto* const wrapper = Glib::wrap(widget);
    if (wrapper == nullptr) {
        throw contract::HostError::failed("gtkmm is not initialized");
    }
    return *wrapper;
}

} // namespace lunebar::ui
