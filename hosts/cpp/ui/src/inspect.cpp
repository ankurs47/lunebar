#include "lunebar/ui/widgets.hpp"

#include <gtk/gtk.h>

#include <memory>
#include <string>

namespace lunebar::ui {

using contract::Value;
using contract::ValueArray;

namespace {

Value text_or_null(const char* text) {
    return text != nullptr ? Value(std::string(text)) : Value();
}

// GTK 4 lends the tooltip text (transfer none): the widget keeps it.
Value tooltip(GtkWidget* widget) {
    return text_or_null(gtk_widget_get_tooltip_text(widget));
}

Value grid_cell(GtkWidget* widget) {
    auto* const parent = gtk_widget_get_parent(widget);
    if (parent == nullptr || !GTK_IS_GRID(parent)) {
        return {};
    }
    int column = 0;
    int row = 0;
    int width = 0;
    int height = 0;
    gtk_grid_query_child(GTK_GRID(parent), widget, &column, &row, &width, &height);
    return Value::object({{"column", column}, {"row", row}, {"width", width}});
}

Value css_classes(GtkWidget* widget) {
    const std::unique_ptr<char*, decltype(&g_strfreev)> classes(gtk_widget_get_css_classes(widget),
                                                                g_strfreev);
    ValueArray names;
    for (auto* name = classes.get(); *name != nullptr; ++name) {
        names.emplace_back(std::string(*name));
    }
    return Value::array(std::move(names));
}

Value children_of(GtkWidget* widget, const WidgetId& id_of) {
    ValueArray children;
    for (auto* child = gtk_widget_get_first_child(widget); child != nullptr;
         child = gtk_widget_get_next_sibling(child)) {
        children.push_back(inspect(child, id_of));
    }
    return Value::array(std::move(children));
}

} // namespace

Value inspect(GtkWidget* widget, const WidgetId& id_of) {
    auto* const label = GTK_IS_LABEL(widget) ? GTK_LABEL(widget) : nullptr;
    const auto id = id_of(widget);
    return Value::object({
        {"id", id ? Value(*id) : Value()},
        {"type", std::string(G_OBJECT_TYPE_NAME(widget))},
        {"sensitive", static_cast<bool>(gtk_widget_is_sensitive(widget))},
        {"classes", css_classes(widget)},
        {"visible", static_cast<bool>(gtk_widget_get_visible(widget))},
        {"text", label != nullptr ? text_or_null(gtk_label_get_text(label)) : Value()},
        {"ellipsized", label != nullptr && gtk_label_get_ellipsize(label) != PANGO_ELLIPSIZE_NONE},
        {"tooltip", tooltip(widget)},
        {"xalign",
         label != nullptr ? Value(static_cast<double>(gtk_label_get_xalign(label))) : Value()},
        {"cell", grid_cell(widget)},
        {"hexpand",
         static_cast<bool>(gtk_widget_compute_expand(widget, GTK_ORIENTATION_HORIZONTAL))},
        // A switch's or toggle's :checked state, which CSS draws.
        {"checked", (gtk_widget_get_state_flags(widget) & GTK_STATE_FLAG_CHECKED) != 0},
        {"children", children_of(widget, id_of)},
    });
}

} // namespace lunebar::ui
