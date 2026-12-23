#pragma once

#include "lunebar/contract/resource.hpp"
#include "lunebar/ui/events.hpp"
#include "lunebar/ui/widgets.hpp"

#include <glibmm/refptr.h>
#include <gtkmm/widget.h>

namespace lunebar::bridge {

/// A widget JS built. It holds the one reference JS owns; freeing the handle takes the widget out
/// of its parent (or destroys a window), so it leaves with its owner.
class WidgetResource final : public contract::Resource {
public:
    /// Takes over the caller's reference; the wrapper is a managed one, so it is deleted with the
    /// widget and the `RefPtr` only counts the reference.
    explicit WidgetResource(GtkWidget* widget) : widget_(adopt(widget)) {}
    ~WidgetResource() override { ui::release(widget_->gobj()); }

    WidgetResource(const WidgetResource&) = delete;
    WidgetResource& operator=(const WidgetResource&) = delete;

    [[nodiscard]] std::string_view kind() const noexcept override { return "widgets"; }
    [[nodiscard]] GtkWidget* widget() const noexcept { return widget_->gobj(); }
    [[nodiscard]] Gtk::Widget& wrapper() const noexcept { return *widget_; }

private:
    // The caller's reference is released when there is no wrapper to hold it (gtkmm not set up),
    // as the constructor never completes.
    static Glib::RefPtr<Gtk::Widget> adopt(GtkWidget* widget) {
        try {
            return Glib::make_refptr_for_instance(&ui::wrapped(widget));
        } catch (...) {
            if (widget != nullptr) {
                g_object_unref(widget);
            }
            throw;
        }
    }

    Glib::RefPtr<Gtk::Widget> widget_;
};

/// A widget event JS listens to: freeing the handle disconnects it.
class ConnectionResource final : public contract::Resource {
public:
    explicit ConnectionResource(std::unique_ptr<ui::Connection> connection) noexcept
        : connection_(std::move(connection)) {}

    [[nodiscard]] std::string_view kind() const noexcept override { return "handlers"; }

private:
    std::unique_ptr<ui::Connection> connection_;
};

} // namespace lunebar::bridge
