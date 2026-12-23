#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/events.hpp"
#include "lunebar/ui/widgets.hpp"

#include "wrapped.hpp"

#include <gtkmm/grid.h>
#include <gtkmm/gridlayoutchild.h>
#include <gtkmm/layoutmanager.h>
#include <gtkmm/levelbar.h>
#include <gtkmm/stack.h>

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
void attach(Gtk::Grid& grid, Gtk::Widget& child, const Args& args) {
    const auto column = cell(args, 1);
    const auto row = cell(args, 2);
    const auto width = std::max(cell(args, 3), 1);
    if (child.get_parent() != &grid) {
        unparent(child.gobj());
        grid.attach(child, column, row, width, 1);
        return;
    }
    const auto layout = grid.get_layout_manager();
    const auto slot =
        layout ? std::dynamic_pointer_cast<Gtk::GridLayoutChild>(layout->get_layout_child(child))
               : nullptr;
    if (!slot) {
        throw HostError::invalid("grid: a cell out of range");
    }
    slot->set_column(column);
    slot->set_row(row);
    slot->set_column_span(width);
}

} // namespace

void invoke_method(GtkWidget* c_widget, std::string_view method, std::span<const Value> values,
                   const WidgetOf& child_of) {
    const Args args(method, values);
    auto& widget = wrapped(c_widget);
    if (auto* const grid = dynamic_cast<Gtk::Grid*>(&widget);
        grid != nullptr && method == "attach") {
        attach(*grid, wrapped(child_of(args.u32(0))), args);
    } else if (auto* const level = dynamic_cast<Gtk::LevelBar*>(&widget);
               level != nullptr && method == "add_offset_value") {
        level->add_offset_value(name_arg(args, 0), args.f64(1));
    } else if (level != nullptr && method == "remove_offset_value") {
        level->remove_offset_value(name_arg(args, 0));
    } else if (auto* const stack = dynamic_cast<Gtk::Stack*>(&widget);
               stack != nullptr && method == "add_named") {
        auto& child = wrapped(child_of(args.u32(0)));
        // Every argument first: a bad name must not leave the child detached.
        const auto name = name_arg(args, 1);
        unparent(child.gobj());
        stack->add(child, name);
    } else {
        throw HostError::invalid(
            std::format("{} has no method '{}'", G_OBJECT_TYPE_NAME(c_widget), method));
    }
}

} // namespace lunebar::ui
