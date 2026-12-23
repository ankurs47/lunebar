#include "lunebar/ui/test_support.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/widgets.hpp"

#include <giomm/fileicon.h>
#include <gtk4-layer-shell.h>
#include <gtkmm/icontheme.h>
#include <gtkmm/popover.h>

#include <format>
#include <limits>
#include <string>
#include <utility>

namespace lunebar::ui {

using contract::HostError;
using contract::Value;

Glib::RefPtr<Gtk::Widget> make_test_window(Gtk::Widget& child, std::optional<std::uint32_t> width,
                                           std::optional<std::uint32_t> height) {
    // A height with no width is ignored; a width needs its height.
    if (width && !height) {
        throw HostError::invalid("argument 3: expected a whole number, got null");
    }
    const auto size = [](std::uint32_t pixels) {
        if (pixels > static_cast<std::uint32_t>(std::numeric_limits<int>::max())) {
            throw HostError::invalid(std::format("a window of {} pixels", pixels));
        }
        return static_cast<int>(pixels);
    };
    const auto default_size = width ? std::pair{size(*width), size(*height)} : std::pair{0, 0};
    // As `make_widget`: the wrapper goes with the object, and the reference sunk here is the one
    // the RefPtr counts.
    GtkWidget* const made = g_object_ref_sink(gtk_window_new());
    auto* const window = dynamic_cast<Gtk::Window*>(Glib::wrap(made));
    if (window == nullptr) {
        g_object_unref(made);
        throw HostError::failed("gtkmm is not initialized");
    }
    gtk_layer_init_for_window(window->gobj());
    gtk_layer_set_anchor(window->gobj(), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    if (width) {
        window->set_default_size(default_size.first, default_size.second);
    }
    window->set_child(child);
    window->present();
    return Glib::make_refptr_for_instance<Gtk::Widget>(window);
}

std::int64_t minimum_width(Gtk::Widget& widget) {
    int minimum = 0;
    int natural = 0;
    int baseline_minimum = 0;
    int baseline_natural = 0;
    widget.measure(Gtk::Orientation::HORIZONTAL, -1, minimum, natural, baseline_minimum,
                   baseline_natural);
    return minimum;
}

Value window_keyboard_mode(Gtk::Widget& widget) {
    Gtk::Widget* shown_by = &widget;
    if (auto* const popover = widget.get_ancestor(Gtk::Popover::get_type())) {
        shown_by = popover->get_parent() != nullptr ? popover->get_parent() : &widget;
    }
    auto* const window = dynamic_cast<Gtk::Window*>(shown_by->get_root());
    if (window == nullptr || gtk_layer_is_layer_window(window->gobj()) == FALSE) {
        return {};
    }
    return {std::string(keyboard_mode_name(*window))};
}

Value icon_shown(Gtk::Image& image) {
    std::string kind = "empty";
    Value value;
    switch (image.get_storage_type()) {
    case Gtk::Image::Type::ICON_NAME:
        kind = "icon_name";
        value = Value(std::string(image.get_icon_name()));
        break;
    case Gtk::Image::Type::GICON:
        kind = "file";
        if (const auto file_icon = std::dynamic_pointer_cast<Gio::FileIcon>(image.get_gicon());
            file_icon && file_icon->get_file()) {
            // A file that is not local has no path.
            if (auto path = file_icon->get_file()->get_path(); !path.empty()) {
                value = Value(std::move(path));
            }
        }
        break;
    case Gtk::Image::Type::PAINTABLE:
        kind = "glyph";
        if (const auto paintable = image.get_paintable()) {
            // glibmm names the type of a class made in C++ `gtkmm__CustomObject_<name>`.
            constexpr std::string_view made_here = "gtkmm__CustomObject_";
            std::string_view name = G_OBJECT_TYPE_NAME(paintable->gobj());
            name.remove_prefix(name.starts_with(made_here) ? made_here.size() : 0);
            value = Value(std::string(name));
        }
        break;
    default:
        break;
    }
    return Value::object({{"kind", Value(std::move(kind))}, {"value", std::move(value)}});
}

Value picture_shown(Gtk::Picture& picture) {
    const auto paintable = picture.get_paintable();
    return paintable ? Value(static_cast<std::int64_t>(paintable->get_intrinsic_width())) : Value();
}

bool icon_theme_has(std::string_view name) {
    const auto display = Gdk::Display::get_default();
    if (!display) {
        throw HostError::failed("no display");
    }
    return Gtk::IconTheme::get_for_display(display)->has_icon(std::string(name));
}

} // namespace lunebar::ui
