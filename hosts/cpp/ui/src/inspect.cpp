#include "lunebar/ui/widgets.hpp"

#include "wrapped.hpp"

#include <gtkmm/grid.h>
#include <gtkmm/label.h>

#include <string>

namespace lunebar::ui {

using contract::Value;
using contract::ValueArray;

namespace {

// gtkmm gives "" for an unset tooltip, and a tooltip of "" is the same to GTK: both are none.
Value tooltip(const Glib::ustring& text) {
    return text.empty() ? Value() : Value(std::string(text));
}

Value grid_cell(Gtk::Widget& widget) {
    const auto* const grid = dynamic_cast<Gtk::Grid*>(widget.get_parent());
    if (grid == nullptr) {
        return {};
    }
    int column = 0;
    int row = 0;
    int width = 0;
    int height = 0;
    grid->query_child(widget, column, row, width, height);
    return Value::object({{"column", column}, {"row", row}, {"width", width}});
}

Value css_classes(const Gtk::Widget& widget) {
    ValueArray names;
    for (const auto& name : widget.get_css_classes()) {
        names.emplace_back(std::string(name));
    }
    return Value::array(std::move(names));
}

Value children_of(Gtk::Widget& widget, const WidgetId& id_of) {
    ValueArray children;
    for (auto* child = widget.get_first_child(); child != nullptr;
         child = child->get_next_sibling()) {
        children.push_back(inspect(child->gobj(), id_of));
    }
    return Value::array(std::move(children));
}

} // namespace

Value inspect(GtkWidget* c_widget, const WidgetId& id_of) {
    auto& widget = wrapped(c_widget);
    const auto* const label = dynamic_cast<Gtk::Label*>(&widget);
    const auto id = id_of(c_widget);
    return Value::object({
        {"id", id ? Value(*id) : Value()},
        {"type", std::string(G_OBJECT_TYPE_NAME(c_widget))},
        {"sensitive", widget.is_sensitive()},
        {"classes", css_classes(widget)},
        {"visible", widget.get_visible()},
        // A label always has text, even "".
        {"text", label != nullptr ? Value(std::string(label->get_text())) : Value()},
        {"ellipsized", label != nullptr && label->get_ellipsize() != Pango::EllipsizeMode::NONE},
        {"tooltip", tooltip(widget.get_tooltip_text())},
        {"xalign", label != nullptr ? Value(static_cast<double>(label->get_xalign())) : Value()},
        {"cell", grid_cell(widget)},
        {"hexpand", widget.compute_expand(Gtk::Orientation::HORIZONTAL)},
        // A switch's or toggle's :checked state, which CSS draws.
        {"checked", (widget.get_state_flags() & Gtk::StateFlags::CHECKED) != Gtk::StateFlags{}},
        {"children", children_of(widget, id_of)},
    });
}

} // namespace lunebar::ui
