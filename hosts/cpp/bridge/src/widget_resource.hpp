#pragma once

#include "lunebar/contract/resource.hpp"
#include "lunebar/ui/widgets.hpp"

#include <gtk/gtk.h>

namespace lunebar::bridge {

/// A widget JS built. It holds the one reference JS owns; freeing the handle takes the widget out
/// of its parent (or destroys a window), so it leaves with its owner.
class WidgetResource final : public contract::Resource {
public:
    /// Takes over the caller's reference.
    explicit WidgetResource(GtkWidget* widget) noexcept : widget_(widget) {}
    ~WidgetResource() override {
        ui::release(widget_);
        g_object_unref(widget_);
    }

    WidgetResource(const WidgetResource&) = delete;
    WidgetResource& operator=(const WidgetResource&) = delete;

    [[nodiscard]] std::string_view kind() const noexcept override { return "widgets"; }
    [[nodiscard]] GtkWidget* widget() const noexcept { return widget_; }

private:
    GtkWidget* widget_;
};

} // namespace lunebar::bridge
