// Putting widgets in containers and taking them out, through each container's own API where it
// keeps state (a flow box's wrappers, an overlay's base child, a stack's pages).
use gtk::prelude::*;

use crate::engine::HostError;

/// Puts `child` right after `after` (first when None) in `parent`, whether or not it's a child
/// yet: a box's or a flow box's children in order, an overlay's on top of its base. A popover goes
/// on any widget, its anchor.
pub(super) fn place(
    parent: &gtk::Widget,
    child: &gtk::Widget,
    after: Option<&gtk::Widget>,
) -> Result<(), HostError> {
    if child.is::<gtk::Popover>() {
        if child.parent().as_ref() != Some(parent) {
            unparent(child);
            child.set_parent(parent);
        }
    } else if let Some(container) = parent.downcast_ref::<gtk::Box>() {
        place_in_box(container, child, after);
    } else if let Some(flow) = parent.downcast_ref::<gtk::FlowBox>() {
        place_in_flow(flow, child, after);
    } else if let Some(overlay) = parent.downcast_ref::<gtk::Overlay>() {
        if child.parent().as_ref() != Some(parent) {
            unparent(child);
            overlay.add_overlay(child);
        }
    } else {
        return Err(HostError::invalid(format!("children don't go in a {}", parent.type_())));
    }
    Ok(())
}

fn place_in_box(container: &gtk::Box, child: &gtk::Widget, after: Option<&gtk::Widget>) {
    if child.parent().as_ref() != Some(container.upcast_ref()) {
        unparent(child);
        container.insert_child_after(child, after);
    } else if child.prev_sibling().as_ref() != after {
        container.reorder_child_after(child, after);
    }
}

// A flow box wraps each child in a GtkFlowBoxChild, and has no reorder: a moved child is put in
// again.
fn place_in_flow(flow: &gtk::FlowBox, child: &gtk::Widget, after: Option<&gtk::Widget>) {
    let wrapper = |w: &gtk::Widget| w.parent().and_downcast::<gtk::FlowBoxChild>();
    if let Some(own) = wrapper(child).filter(|w| w.parent().as_ref() == Some(flow.upcast_ref())) {
        let before = own.prev_sibling().and_downcast::<gtk::FlowBoxChild>().and_then(|w| w.child());
        if before.as_ref() == after {
            return;
        }
        flow.remove(child);
    } else {
        unparent(child);
    }
    let position = after.and_then(wrapper).map_or(0, |w| w.index() + 1);
    flow.insert(child, position);
    // The flow box lays out its wrappers, which stay visible when the child hides: a hidden
    // child would leave a gap. The binding goes with the wrapper.
    if let Some(own) = wrapper(child) {
        child.bind_property("visible", &own, "visible").sync_create().build();
    }
}

/// Takes `child` out of whatever holds it.
pub fn unparent(child: &gtk::Widget) {
    let Some(parent) = child.parent() else { return };
    // A popover is attached to its anchor, not a child in the anchor's own slot.
    if let Some(popover) = child.downcast_ref::<gtk::Popover>() {
        // Ends its grab through GTK before it loses its anchor.
        popover.popdown();
        popover.unparent();
    } else if let Some(container) = parent.downcast_ref::<gtk::Box>() {
        container.remove(child);
    } else if let Some(wrapper) = parent.downcast_ref::<gtk::FlowBoxChild>() {
        match wrapper.parent().and_downcast::<gtk::FlowBox>() {
            Some(flow) => flow.remove(child),
            None => wrapper.set_child(None::<&gtk::Widget>),
        }
    } else if let Some(grid) = parent.downcast_ref::<gtk::Grid>() {
        grid.remove(child);
    } else if let Some(stack) = parent.downcast_ref::<gtk::Stack>() {
        stack.remove(child);
    } else if let Some(overlay) = parent.downcast_ref::<gtk::Overlay>() {
        if overlay.child().as_ref() == Some(child) {
            overlay.set_child(None::<&gtk::Widget>);
        } else {
            overlay.remove_overlay(child);
        }
    } else if let Some(viewport) = parent.downcast_ref::<gtk::Viewport>() {
        // A scrolled window wraps a child that doesn't scroll itself in a viewport.
        match viewport.parent().and_downcast::<gtk::ScrolledWindow>() {
            Some(scroll) => scroll.set_child(None::<&gtk::Widget>),
            None => viewport.set_child(None::<&gtk::Widget>),
        }
    } else if let Some(center) = parent.downcast_ref::<gtk::CenterBox>() {
        empty_center_slot(center, child);
    } else if !clear_single_child(&parent) {
        child.unparent();
    }
}

/// Empties the child slot of a container that holds one child; false when `parent` isn't one.
fn clear_single_child(parent: &gtk::Widget) -> bool {
    let none = None::<&gtk::Widget>;
    if let Some(button) = parent.downcast_ref::<gtk::Button>() {
        button.set_child(none);
    } else if let Some(window) = parent.downcast_ref::<gtk::Window>() {
        window.set_child(none);
    } else if let Some(popover) = parent.downcast_ref::<gtk::Popover>() {
        popover.set_child(none);
    } else if let Some(scroll) = parent.downcast_ref::<gtk::ScrolledWindow>() {
        scroll.set_child(none);
    } else if let Some(revealer) = parent.downcast_ref::<gtk::Revealer>() {
        revealer.set_child(none);
    } else {
        return false;
    }
    true
}

fn empty_center_slot(center: &gtk::CenterBox, child: &gtk::Widget) {
    type Setter = fn(&gtk::CenterBox, Option<&gtk::Widget>);
    let slots: [(Option<gtk::Widget>, Setter); 3] = [
        (center.start_widget(), gtk::CenterBox::set_start_widget),
        (center.center_widget(), gtk::CenterBox::set_center_widget),
        (center.end_widget(), gtk::CenterBox::set_end_widget),
    ];
    for (slot, set) in slots {
        if slot.as_ref() == Some(child) {
            set(center, None);
        }
    }
}
