#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/events.hpp"
#include "lunebar/ui/widgets.hpp"

#include <gtk/gtk.h>

#include <format>
#include <limits>

namespace lunebar::ui {

using contract::Args;
using contract::HostError;
using contract::Value;

namespace {

// A name GTK reads to its first NUL: `label\0x` would be `label`.
std::string name_arg(const Args& args, std::size_t index) {
    auto name = args.string(index);
    if (name.contains('\0')) {
        throw HostError::invalid("a name can't hold a NUL character");
    }
    return name;
}

int cell(const Args& args, std::size_t index) {
    const auto n = args.i64(index);
    if (n < std::numeric_limits<int>::min() || n > std::numeric_limits<int>::max()) {
        throw HostError::invalid("grid: a cell out of range");
    }
    return static_cast<int>(n);
}

// `attach(child, column, row, width)`: a child already in the grid is moved rather than re-added.
void attach(GtkWidget* grid, GtkWidget* child, const Args& args) {
    const auto column = cell(args, 1);
    const auto row = cell(args, 2);
    const auto width = std::max(cell(args, 3), 1);
    if (gtk_widget_get_parent(child) != grid) {
        unparent(child);
        gtk_grid_attach(GTK_GRID(grid), child, column, row, width, 1);
        return;
    }
    auto* const layout = gtk_widget_get_layout_manager(grid);
    auto* const slot =
        layout != nullptr ? gtk_layout_manager_get_layout_child(layout, child) : nullptr;
    if (slot == nullptr || (GTK_IS_GRID_LAYOUT_CHILD(slot) == 0)) {
        throw HostError::invalid("grid: a cell out of range");
    }
    gtk_grid_layout_child_set_column(GTK_GRID_LAYOUT_CHILD(slot), column);
    gtk_grid_layout_child_set_row(GTK_GRID_LAYOUT_CHILD(slot), row);
    gtk_grid_layout_child_set_column_span(GTK_GRID_LAYOUT_CHILD(slot), width);
}

} // namespace

void invoke_method(GtkWidget* widget, std::string_view method, std::span<const Value> values,
                   const WidgetOf& child_of) {
    const Args args(method, values);
    if (GTK_IS_GRID(widget) && method == "attach") {
        attach(widget, child_of(args.u32(0)), args);
    } else if (GTK_IS_LEVEL_BAR(widget) && method == "add_offset_value") {
        gtk_level_bar_add_offset_value(GTK_LEVEL_BAR(widget), name_arg(args, 0).c_str(),
                                       args.f64(1));
    } else if (GTK_IS_LEVEL_BAR(widget) && method == "remove_offset_value") {
        gtk_level_bar_remove_offset_value(GTK_LEVEL_BAR(widget), name_arg(args, 0).c_str());
    } else if (GTK_IS_STACK(widget) && method == "add_named") {
        auto* const child = child_of(args.u32(0));
        // Every argument first: a bad name must not leave the child detached.
        const auto name = name_arg(args, 1);
        unparent(child);
        gtk_stack_add_named(GTK_STACK(widget), child, name.c_str());
    } else {
        throw HostError::invalid(
            std::format("{} has no method '{}'", G_OBJECT_TYPE_NAME(widget), method));
    }
}

} // namespace lunebar::ui
