// Where a widget sits on its output, for what the JS layer places against it: a dropdown's
// alignment and height cap (dropdowns.md, "Sizing and placement").
use std::rc::{Rc, Weak};

use gtk::prelude::*;

use super::super::Bridge;
use super::super::bindings::geometry as host_geometry;
use crate::engine::Host;
use crate::value::{HostError, Value};

pub(crate) fn register(host: &Host, weak: &Weak<Bridge>) {
    host_geometry::register(host, weak, Rc::new(Handlers));
}

struct Handlers;

impl host_geometry::Handlers for Handlers {
    fn geometry(&self, b: &Rc<Bridge>, widget: u32) -> Result<Value, HostError> {
        Ok(b.widget(widget).ok().and_then(|w| geometry(&w)).unwrap_or(Value::Null))
    }
}

fn geometry(widget: &gtk::Widget) -> Option<Value> {
    if !widget.is_mapped() {
        return None;
    }
    let root = widget.root()?;
    let bounds = widget.compute_bounds(&root)?;
    let monitor_height = root
        .surface()
        .and_then(|s| widget.display().monitor_at_surface(&s))
        .map(|m| m.geometry().height());
    Some(Value::object([
        ("x", f64::from(bounds.x()).into()),
        ("width", f64::from(bounds.width()).into()),
        ("window_width", root.width().into()),
        ("window_height", root.height().into()),
        ("monitor_height", monitor_height.into()),
    ]))
}
