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
    explicit WidgetResource(Glib::RefPtr<Gtk::Widget> widget) noexcept
        : widget_(std::move(widget)) {}
    ~WidgetResource() override { ui::release(*widget_); }

    WidgetResource(const WidgetResource&) = delete;
    WidgetResource& operator=(const WidgetResource&) = delete;

    [[nodiscard]] std::string_view kind() const noexcept override { return "widgets"; }
    [[nodiscard]] Gtk::Widget& widget() const noexcept { return *widget_; }

private:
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
