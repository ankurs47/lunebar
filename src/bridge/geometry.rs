// Where a widget sits on its output, for what the JS layer places against it: a dropdown's
// alignment and height cap (dropdowns.md, "Sizing and placement").
use std::rc::Weak;

use gtk::prelude::*;

use super::{Bridge, add};
use crate::engine::{Host, Value};

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    // geometry(widget): `{ x, width, window_width, window_height, monitor_height }`, or null when
    // the widget isn't shown. `x` is from the window's left edge; `monitor_height` is null until
    // the window is known to be on a monitor.
    add(host, weak, "geometry", |b, args| {
        Ok(b.widget(args.u32(0)?).ok().and_then(|w| geometry(&w)).unwrap_or(Value::Null))
    });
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
