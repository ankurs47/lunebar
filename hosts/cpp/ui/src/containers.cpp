#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/widgets.hpp"

#include <gtk/gtk.h>

#include <format>

namespace lunebar::ui {

using contract::HostError;

namespace {

GtkWidget* flow_wrapper(GtkWidget* child) {
    auto* const parent = gtk_widget_get_parent(child);
    return parent != nullptr && GTK_IS_FLOW_BOX_CHILD(parent) ? parent : nullptr;
}

// Whether `after` sits in `parent`'s own child list; only a box or flow box orders its children.
bool is_slot_in(GtkWidget* parent, GtkWidget* after) {
    if (GTK_IS_FLOW_BOX(parent)) {
        auto* const wrapper = flow_wrapper(after);
        return wrapper != nullptr && gtk_widget_get_parent(wrapper) == parent;
    }
    return !GTK_IS_BOX(parent) || gtk_widget_get_parent(after) == parent;
}

void place_in_box(GtkWidget* box, GtkWidget* child, GtkWidget* after) {
    if (gtk_widget_get_parent(child) != box) {
        unparent(child);
        gtk_box_insert_child_after(GTK_BOX(box), child, after);
    } else if (gtk_widget_get_prev_sibling(child) != after) {
        gtk_box_reorder_child_after(GTK_BOX(box), child, after);
    }
}

// A flow box wraps each child in a GtkFlowBoxChild, and has no reorder: a moved child is put in
// again.
void place_in_flow(GtkWidget* flow, GtkWidget* child, GtkWidget* after) {
    if (auto* const own = flow_wrapper(child);
        own != nullptr && gtk_widget_get_parent(own) == flow) {
        auto* const before = gtk_widget_get_prev_sibling(own);
        // A popover anchored on the flow box is a sibling too, and is no wrapper.
        auto* const before_child = before != nullptr && GTK_IS_FLOW_BOX_CHILD(before)
                                       ? gtk_flow_box_child_get_child(GTK_FLOW_BOX_CHILD(before))
                                       : nullptr;
        if (before_child == after) {
            return;
        }
        gtk_flow_box_remove(GTK_FLOW_BOX(flow), child);
    } else {
        unparent(child);
    }
    auto* const anchor = after != nullptr ? flow_wrapper(after) : nullptr;
    const auto position =
        anchor != nullptr ? gtk_flow_box_child_get_index(GTK_FLOW_BOX_CHILD(anchor)) + 1 : 0;
    gtk_flow_box_insert(GTK_FLOW_BOX(flow), child, position);
    // The flow box lays out its wrappers, which stay visible when the child hides: a hidden child
    // would leave a gap. The binding goes with the wrapper.
    if (auto* const own = flow_wrapper(child)) {
        g_object_bind_property(child, "visible", own, "visible", G_BINDING_SYNC_CREATE);
    }
}

void empty_center_slot(GtkWidget* center, GtkWidget* child) {
    auto* const box = GTK_CENTER_BOX(center);
    if (gtk_center_box_get_start_widget(box) == child) {
        gtk_center_box_set_start_widget(box, nullptr);
    }
    if (gtk_center_box_get_center_widget(box) == child) {
        gtk_center_box_set_center_widget(box, nullptr);
    }
    if (gtk_center_box_get_end_widget(box) == child) {
        gtk_center_box_set_end_widget(box, nullptr);
    }
}

/// Empties the child slot of a container that holds one child; false when `parent` is not one.
bool clear_single_child(GtkWidget* parent) {
    if (GTK_IS_BUTTON(parent)) {
        gtk_button_set_child(GTK_BUTTON(parent), nullptr);
    } else if (GTK_IS_WINDOW(parent)) {
        gtk_window_set_child(GTK_WINDOW(parent), nullptr);
    } else if (GTK_IS_POPOVER(parent)) {
        gtk_popover_set_child(GTK_POPOVER(parent), nullptr);
    } else if (GTK_IS_SCROLLED_WINDOW(parent)) {
        gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(parent), nullptr);
    } else if (GTK_IS_REVEALER(parent)) {
        gtk_revealer_set_child(GTK_REVEALER(parent), nullptr);
    } else {
        return false;
    }
    return true;
}

void unparent_from_overlay(GtkWidget* overlay, GtkWidget* child) {
    if (gtk_overlay_get_child(GTK_OVERLAY(overlay)) == child) {
        gtk_overlay_set_child(GTK_OVERLAY(overlay), nullptr);
    } else {
        gtk_overlay_remove_overlay(GTK_OVERLAY(overlay), child);
    }
}

void unparent_from_viewport(GtkWidget* viewport) {
    // A scrolled window wraps a child that doesn't scroll itself in a viewport.
    auto* const scroll = gtk_widget_get_parent(viewport);
    if (scroll != nullptr && GTK_IS_SCROLLED_WINDOW(scroll)) {
        gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), nullptr);
    } else {
        gtk_viewport_set_child(GTK_VIEWPORT(viewport), nullptr);
    }
}

void unparent_from_flow_wrapper(GtkWidget* wrapper, GtkWidget* child) {
    auto* const flow = gtk_widget_get_parent(wrapper);
    if (flow != nullptr && GTK_IS_FLOW_BOX(flow)) {
        gtk_flow_box_remove(GTK_FLOW_BOX(flow), child);
    } else {
        gtk_flow_box_child_set_child(GTK_FLOW_BOX_CHILD(wrapper), nullptr);
    }
}

} // namespace

void place(GtkWidget* parent, GtkWidget* child, GtkWidget* after) {
    // Checked before `child` moves: GTK would only log a critical, and by then the child is gone.
    if (after != nullptr && !is_slot_in(parent, after)) {
        throw HostError::invalid("place: `after` is not a child of the container");
    }
    if (after == child) {
        throw HostError::invalid("place: a widget can't go after itself");
    }
    if (GTK_IS_POPOVER(child)) {
        if (gtk_widget_get_parent(child) != parent) {
            unparent(child);
            gtk_widget_set_parent(child, parent);
        }
    } else if (GTK_IS_BOX(parent)) {
        place_in_box(parent, child, after);
    } else if (GTK_IS_FLOW_BOX(parent)) {
        place_in_flow(parent, child, after);
    } else if (GTK_IS_OVERLAY(parent)) {
        if (gtk_widget_get_parent(child) != parent) {
            unparent(child);
            gtk_overlay_add_overlay(GTK_OVERLAY(parent), child);
        }
    } else {
        throw HostError::invalid(
            std::format("children don't go in a {}", G_OBJECT_TYPE_NAME(parent)));
    }
}

void unparent(GtkWidget* child) {
    auto* const parent = gtk_widget_get_parent(child);
    if (parent == nullptr) {
        return;
    }
    // A popover is attached to its anchor, not a child in the anchor's own slot.
    if (GTK_IS_POPOVER(child)) {
        // Ends its grab through GTK before it loses its anchor.
        gtk_popover_popdown(GTK_POPOVER(child));
        gtk_widget_unparent(child);
    } else if (GTK_IS_BOX(parent)) {
        gtk_box_remove(GTK_BOX(parent), child);
    } else if (GTK_IS_FLOW_BOX_CHILD(parent)) {
        unparent_from_flow_wrapper(parent, child);
    } else if (GTK_IS_GRID(parent)) {
        gtk_grid_remove(GTK_GRID(parent), child);
    } else if (GTK_IS_STACK(parent)) {
        gtk_stack_remove(GTK_STACK(parent), child);
    } else if (GTK_IS_OVERLAY(parent)) {
        unparent_from_overlay(parent, child);
    } else if (GTK_IS_VIEWPORT(parent)) {
        unparent_from_viewport(parent);
    } else if (GTK_IS_CENTER_BOX(parent)) {
        empty_center_slot(parent, child);
    } else if (!clear_single_child(parent)) {
        gtk_widget_unparent(child);
    }
}

void release(GtkWidget* widget) {
    if (GTK_IS_WINDOW(widget)) {
        gtk_window_destroy(GTK_WINDOW(widget));
    } else {
        unparent(widget);
    }
}

} // namespace lunebar::ui
