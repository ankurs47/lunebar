// Widgets by handle (architecture.md, "Components are gtk::Widgets"). Rather than one binding per
// primitive, a few generic host functions: make a primitive, set and get GObject properties by
// name (properties.rs), CSS classes, children (containers.rs), events (events.rs), and the few
// methods that aren't properties (methods.rs).
use std::rc::{Rc, Weak};

use gtk::prelude::*;

use super::super::bindings::widgets as host_widgets;
use super::super::guards::Widget;
use super::super::{Bridge, Events, Handle};
use super::containers::{place, unparent};
use super::entries;
use super::events::{connect, emit};
use super::pictures::set_file;
use super::properties::{get_property, set_property};
use crate::engine::Host;
use crate::services::compositor::caps::Cap;
use crate::ui::widgets::graph::Graph;
use crate::value::{HostError, Value};

pub(crate) fn register(host: &Host, weak: &Weak<Bridge>) {
    host_widgets::register(host, weak, Rc::new(Handlers));
}

struct Handlers;

impl host_widgets::Handlers for Handlers {
    fn widget(&self, b: &Rc<Bridge>, kind: String) -> Result<Value, HostError> {
        Ok(b.handles.insert(Handle::new(Widget(make(b, &kind)?))).into())
    }

    fn set(
        &self,
        b: &Rc<Bridge>,
        widget: u32,
        property: String,
        value: &Value,
    ) -> Result<Value, HostError> {
        let w = b.widget(widget)?;
        match w.downcast_ref::<gtk::Picture>() {
            Some(picture) if property == "file" => set_file(b, widget, picture, value)?,
            _ => set_property(b, w.upcast_ref(), &property, value)?,
        }
        Ok(Value::Null)
    }

    fn get(&self, b: &Rc<Bridge>, widget: u32, property: String) -> Result<Value, HostError> {
        // A freed widget reads as null: an owner may free its widgets before a container forgets them.
        match b.widget(widget) {
            Ok(w) => get_property(w.upcast_ref(), &property),
            Err(_) => Ok(Value::Null),
        }
    }

    fn classes(
        &self,
        b: &Rc<Bridge>,
        widget: u32,
        add: Vec<String>,
        remove: Vec<String>,
    ) -> Result<Value, HostError> {
        let w = b.widget(widget)?;
        add.iter().for_each(|c| w.add_css_class(c));
        remove.iter().for_each(|c| w.remove_css_class(c));
        Ok(Value::Null)
    }

    fn place(
        &self,
        b: &Rc<Bridge>,
        parent: u32,
        child: u32,
        after: u32,
    ) -> Result<Value, HostError> {
        let (Ok(parent), Ok(child)) = (b.widget(parent), b.widget(child)) else {
            return Ok(Value::Null);
        };
        let after = match after {
            0 => None,
            id => b.widget(id).ok(),
        };
        place(&parent, &child, after.as_ref())?;
        Ok(Value::Null)
    }

    fn remove(&self, b: &Rc<Bridge>, _: u32, child: u32) -> Result<Value, HostError> {
        if let Ok(child) = b.widget(child) {
            unparent(&child);
        }
        Ok(Value::Null)
    }

    fn connect(
        &self,
        b: &Rc<Bridge>,
        widget: u32,
        event: String,
        events: Events,
    ) -> Result<Handle, HostError> {
        connect(&b.widget(widget)?, &event, &events)
    }

    fn invoke(
        &self,
        b: &Rc<Bridge>,
        widget: u32,
        method: String,
        args: &[Value],
    ) -> Result<Value, HostError> {
        super::methods::invoke(b, widget, &method, args)
    }

    fn emit(
        &self,
        b: &Rc<Bridge>,
        widget: u32,
        event: String,
        value: &Value,
    ) -> Result<Value, HostError> {
        emit(b, widget, &event, value)
    }

    fn inspect(&self, b: &Rc<Bridge>, widget: u32) -> Result<Value, HostError> {
        Ok(inspect(b, &b.widget(widget)?))
    }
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
