// Widgets by handle (architecture.md, "Components are gtk::Widgets"). Rather than one binding per
// primitive, a few generic host functions: make a primitive, set and get GObject properties by
// name (properties.rs), CSS classes, children (containers.rs), events (events.rs), and the few
// methods that aren't properties (methods.rs).
use std::rc::Weak;

use gtk::prelude::*;

use super::containers::{place, unparent};
use super::entries;
use super::events::{connect, emit};
use super::guards::Widget;
use super::pictures::set_file;
use super::properties::{get_property, set_property};
use super::{Bridge, Handle, add, add_subscription};
use crate::compositor::caps::Cap;
use crate::engine::{Host, HostError, Value};
use crate::widgets::graph::Graph;

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    add(host, weak, "widget", |b, args| {
        Ok(b.handles.insert(Handle::new(Widget(make(b, &args.string(0)?)?))).into())
    });
    add(host, weak, "set", |b, args| {
        let id = args.u32(0)?;
        let widget = b.widget(id)?;
        let name = args.string(1)?;
        match widget.downcast_ref::<gtk::Picture>() {
            Some(picture) if name == "file" => set_file(b, id, picture, args.get(2))?,
            _ => set_property(b, widget.upcast_ref(), &name, args.get(2))?,
        }
        Ok(Value::Null)
    });
    // A freed widget reads as null: an owner may free its widgets before a container forgets them.
    add(host, weak, "get", |b, args| match b.widget(args.u32(0)?) {
        Ok(widget) => get_property(widget.upcast_ref(), &args.string(1)?),
        Err(_) => Ok(Value::Null),
    });
    add(host, weak, "classes", |b, args| {
        let widget = b.widget(args.u32(0)?)?;
        args.strings(1)?.iter().for_each(|c| widget.add_css_class(c));
        args.strings(2)?.iter().for_each(|c| widget.remove_css_class(c));
        Ok(Value::Null)
    });
    add(host, weak, "place", |b, args| {
        let (Ok(parent), Ok(child)) = (b.widget(args.u32(0)?), b.widget(args.u32(1)?)) else {
            return Ok(Value::Null);
        };
        let after = match args.u32(2)? {
            0 => None,
            id => b.widget(id).ok(),
        };
        place(&parent, &child, after.as_ref())?;
        Ok(Value::Null)
    });
    add(host, weak, "remove", |b, args| {
        if let Ok(child) = b.widget(args.u32(1)?) {
            unparent(&child);
        }
        Ok(Value::Null)
    });
    // connect(widget, event): the event's payloads as `event` (events.rs).
    add_subscription(host, weak, "connect", |b, args, events| {
        connect(&b.widget(args.u32(0)?)?, &args.string(1)?, &events)
    });
    add(host, weak, "invoke", |b, args| super::methods::invoke(b, &args));
    add(host, weak, "emit", |b, args| emit(b, &args));
    // inspect(widget): its tree as plain values, for tests.
    add(host, weak, "inspect", |b, args| Ok(inspect(b, &b.widget(args.u32(0)?)?)));
}

/// `{ id, type, classes, visible, sensitive, text, tooltip, xalign, cell, hexpand, checked,
/// children }` for `widget` and everything under it; `id` is its handle when JS made it, else
/// null, `text` and `xalign` a label's (else null), `tooltip` its tooltip text or null, `cell` a grid child's `{ column, row, width }`,
/// else null; `hexpand` whether it takes spare width, its own or from a child, as GTK computes it.
fn inspect(b: &Bridge, widget: &gtk::Widget) -> Value {
    let mut children = Vec::new();
    let mut child = widget.first_child();
    while let Some(c) = child {
        children.push(inspect(b, &c));
        child = c.next_sibling();
    }
    let classes: Vec<String> = widget.css_classes().iter().map(ToString::to_string).collect();
    let label = widget.downcast_ref::<gtk::Label>();
    let text = label.map(|l| l.text().to_string());
    let ellipsized = label.is_some_and(|l| l.ellipsize() != gtk::pango::EllipsizeMode::None);
    Value::object([
        ("id", b.handles.widget_id(widget).into()),
        ("type", widget.type_().name().into()),
        ("sensitive", widget.is_sensitive().into()),
        ("classes", classes.into()),
        ("visible", widget.is_visible().into()),
        ("text", text.into()),
        ("ellipsized", ellipsized.into()),
        ("tooltip", widget.tooltip_text().map(|t| t.to_string()).into()),
        ("xalign", label.map(|l| f64::from(l.xalign())).into()),
        ("cell", grid_cell(widget)),
        ("hexpand", widget.compute_expand(gtk::Orientation::Horizontal).into()),
        // A switch's or toggle's :checked state, which CSS draws.
        ("checked", widget.state_flags().contains(gtk::StateFlags::CHECKED).into()),
        ("children", Value::Array(children)),
    ])
}

fn grid_cell(widget: &gtk::Widget) -> Value {
    let Some(grid) = widget.parent().and_downcast::<gtk::Grid>() else { return Value::Null };
    let (column, row, width, _) = grid.query_child(widget);
    Value::object([("column", column.into()), ("row", row.into()), ("width", width.into())])
}

impl Bridge {
    pub fn widget(&self, id: u32) -> Result<gtk::Widget, HostError> {
        self.handles.widget(id).ok_or_else(|| HostError::invalid(format!("no widget {id}")))
    }
}

// The primitives' GTK widgets, by the names the JS layer uses.
fn make(b: &Bridge, kind: &str) -> Result<gtk::Widget, HostError> {
    // GTK panics if asked for a widget before it starts (no display, as in `--test` on CI).
    if !gtk::is_initialized() {
        return Err(HostError::failed("no display: GTK hasn't started"));
    }
    Ok(match kind {
        "box" => gtk::Box::new(gtk::Orientation::Horizontal, 0).upcast(),
        "center_box" => gtk::CenterBox::new().upcast(),
        "label" => gtk::Label::new(None).upcast(),
        "button" => gtk::Button::new().upcast(),
        "image" => gtk::Image::new().upcast(),
        "picture" => gtk::Picture::new().upcast(),
        "popover" => gtk::Popover::new().upcast(),
        "scroll" => gtk::ScrolledWindow::new().upcast(),
        "grid" => gtk::Grid::new().upcast(),
        "flow" => gtk::FlowBox::new().upcast(),
        "overlay" => gtk::Overlay::new().upcast(),
        "stack" => gtk::Stack::new().upcast(),
        "revealer" => gtk::Revealer::new().upcast(),
        "separator" => gtk::Separator::new(gtk::Orientation::Horizontal).upcast(),
        "level_bar" => gtk::LevelBar::new().upcast(),
        "spinner" => gtk::Spinner::new().upcast(),
        "graph" => Graph::new().upcast(),
        "scale" => gtk::Scale::new(gtk::Orientation::Horizontal, None::<&gtk::Adjustment>).upcast(),
        "switch" => gtk::Switch::new().upcast(),
        "entry" => {
            entries::entry(b.options.services.compositor().caps().has(Cap::EntryKeys)).upcast()
        }
        other => return Err(HostError::invalid(format!("no widget type '{other}'"))),
    })
}
