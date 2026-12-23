#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/widgets.hpp"

#include <gtkmm/widget.h>

namespace lunebar::ui {

Gtk::Widget& wrapped(GtkWidget* widget) {
    if (widget == nullptr) {
        throw contract::HostError::failed("no widget");
    }
    auto* const wrapper = Glib::wrap(widget);
    if (wrapper == nullptr) {
        throw contract::HostError::failed("gtkmm is not initialized");
    }
    return *wrapper;
}

} // namespace lunebar::ui
