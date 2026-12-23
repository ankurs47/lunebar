#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/widgets.hpp"

#include "wrapped.hpp"

#include <glibmm/binding.h>
#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/centerbox.h>
#include <gtkmm/flowbox.h>
#include <gtkmm/grid.h>
#include <gtkmm/overlay.h>
#include <gtkmm/popover.h>
#include <gtkmm/revealer.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/stack.h>
#include <gtkmm/viewport.h>
#include <gtkmm/window.h>

#include <format>

namespace lunebar::ui {

using contract::HostError;

namespace {

void detach(Gtk::Widget& child);

Gtk::FlowBoxChild* flow_wrapper(Gtk::Widget& child) {
    return dynamic_cast<Gtk::FlowBoxChild*>(child.get_parent());
}

// Whether `after` sits in `parent`'s own child list; only a box or flow box orders its children.
bool is_slot_in(Gtk::Widget& parent, Gtk::Widget& after) {
    if (dynamic_cast<Gtk::FlowBox*>(&parent) != nullptr) {
        auto* const wrapper = flow_wrapper(after);
        return wrapper != nullptr && wrapper->get_parent() == &parent;
    }
    return dynamic_cast<Gtk::Box*>(&parent) == nullptr || after.get_parent() == &parent;
}

void place_in_box(Gtk::Box& box, Gtk::Widget& child, Gtk::Widget* after) {
    if (child.get_parent() != &box) {
        detach(child);
        if (after != nullptr) {
            box.insert_child_after(child, *after);
        } else {
            box.prepend(child);
        }
    } else if (child.get_prev_sibling() != after) {
        if (after != nullptr) {
            box.reorder_child_after(child, *after);
        } else {
            box.reorder_child_at_start(child);
        }
    }
}

// A flow box wraps each child in a Gtk::FlowBoxChild, and has no reorder: a moved child is put in
// again.
void place_in_flow(Gtk::FlowBox& flow, Gtk::Widget& child, Gtk::Widget* after) {
    if (auto* const own = flow_wrapper(child); own != nullptr && own->get_parent() == &flow) {
        // A popover anchored on the flow box is a sibling too, and is no wrapper.
        const auto* const before = dynamic_cast<Gtk::FlowBoxChild*>(own->get_prev_sibling());
        if ((before != nullptr ? before->get_child() : nullptr) == after) {
            return;
        }
        flow.remove(child);
    } else {
        detach(child);
    }
    auto* const anchor = after != nullptr ? flow_wrapper(*after) : nullptr;
    flow.insert(child, anchor != nullptr ? anchor->get_index() + 1 : 0);
    // The flow box lays out its wrappers, which stay visible when the child hides: a hidden child
    // would leave a gap. The binding goes with the wrapper.
    if (auto* const own = flow_wrapper(child)) {
        Glib::Binding::bind_property(child.property_visible(), own->property_visible(),
                                     Glib::Binding::Flags::SYNC_CREATE);
    }
}

void empty_center_slot(Gtk::CenterBox& center, Gtk::Widget& child) {
    if (center.get_start_widget() == &child) {
        center.unset_start_widget();
    }
    if (center.get_center_widget() == &child) {
        center.unset_center_widget();
    }
    if (center.get_end_widget() == &child) {
        center.unset_end_widget();
    }
}

/// Empties the child slot of a container that holds one child; false when `parent` is not one.
bool clear_single_child(Gtk::Widget& parent) {
    if (auto* const button = dynamic_cast<Gtk::Button*>(&parent)) {
        button->unset_child();
    } else if (auto* const window = dynamic_cast<Gtk::Window*>(&parent)) {
        window->unset_child();
    } else if (auto* const popover = dynamic_cast<Gtk::Popover*>(&parent)) {
        popover->unset_child();
    } else if (auto* const scroll = dynamic_cast<Gtk::ScrolledWindow*>(&parent)) {
        scroll->unset_child();
    } else if (auto* const revealer = dynamic_cast<Gtk::Revealer*>(&parent)) {
        revealer->unset_child();
    } else {
        return false;
    }
    return true;
}

void unparent_from_overlay(Gtk::Overlay& overlay, Gtk::Widget& child) {
    if (overlay.get_child() == &child) {
        overlay.unset_child();
    } else {
        overlay.remove_overlay(child);
    }
}

void unparent_from_viewport(Gtk::Viewport& viewport) {
    // A scrolled window wraps a child that doesn't scroll itself in a viewport.
    if (auto* const scroll = dynamic_cast<Gtk::ScrolledWindow*>(viewport.get_parent())) {
        scroll->unset_child();
    } else {
        viewport.unset_child();
    }
}

void unparent_from_flow_wrapper(Gtk::FlowBoxChild& wrapper, Gtk::Widget& child) {
    if (auto* const flow = dynamic_cast<Gtk::FlowBox*>(wrapper.get_parent())) {
        flow->remove(child);
    } else {
        wrapper.unset_child();
    }
}

/// Takes `child` out of whatever holds it, through that container's own API.
void detach(Gtk::Widget& child) {
    auto* const parent = child.get_parent();
    if (parent == nullptr) {
        return;
    }
    // A popover is attached to its anchor, not a child in the anchor's own slot.
    if (auto* const popover = dynamic_cast<Gtk::Popover*>(&child)) {
        // Ends its grab through GTK before it loses its anchor.
        popover->popdown();
        child.unparent();
    } else if (auto* const box = dynamic_cast<Gtk::Box*>(parent)) {
        box->remove(child);
    } else if (auto* const wrapper = dynamic_cast<Gtk::FlowBoxChild*>(parent)) {
        unparent_from_flow_wrapper(*wrapper, child);
    } else if (auto* const grid = dynamic_cast<Gtk::Grid*>(parent)) {
        grid->remove(child);
    } else if (auto* const stack = dynamic_cast<Gtk::Stack*>(parent)) {
        stack->remove(child);
    } else if (auto* const overlay = dynamic_cast<Gtk::Overlay*>(parent)) {
        unparent_from_overlay(*overlay, child);
    } else if (auto* const viewport = dynamic_cast<Gtk::Viewport*>(parent)) {
        unparent_from_viewport(*viewport);
    } else if (auto* const center = dynamic_cast<Gtk::CenterBox*>(parent)) {
        empty_center_slot(*center, child);
    } else if (!clear_single_child(*parent)) {
        child.unparent();
    }
}

} // namespace

void place(GtkWidget* c_parent, GtkWidget* c_child, GtkWidget* c_after) {
    auto& parent = wrapped(c_parent);
    auto& child = wrapped(c_child);
    auto* const after = c_after != nullptr ? &wrapped(c_after) : nullptr;
    // Checked before `child` moves: GTK would only log a critical, and by then the child is gone.
    if (after != nullptr && !is_slot_in(parent, *after)) {
        throw HostError::invalid("place: `after` is not a child of the container");
    }
    if (after == &child) {
        throw HostError::invalid("place: a widget can't go after itself");
    }
    if (dynamic_cast<Gtk::Popover*>(&child) != nullptr) {
        if (child.get_parent() != &parent) {
            detach(child);
            child.set_parent(parent);
        }
    } else if (auto* const box = dynamic_cast<Gtk::Box*>(&parent)) {
        place_in_box(*box, child, after);
    } else if (auto* const flow = dynamic_cast<Gtk::FlowBox*>(&parent)) {
        place_in_flow(*flow, child, after);
    } else if (auto* const overlay = dynamic_cast<Gtk::Overlay*>(&parent)) {
        if (child.get_parent() != &parent) {
            detach(child);
            overlay->add_overlay(child);
        }
    } else {
        throw HostError::invalid(
            std::format("children don't go in a {}", G_OBJECT_TYPE_NAME(c_parent)));
    }
}

void unparent(GtkWidget* child) {
    detach(wrapped(child));
}

void release(GtkWidget* c_widget) {
    auto& widget = wrapped(c_widget);
    if (auto* const window = dynamic_cast<Gtk::Window*>(&widget)) {
        window->destroy();
    } else {
        detach(widget);
    }
}

} // namespace lunebar::ui
