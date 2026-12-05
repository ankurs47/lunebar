// Widgets by handle (architecture.md, "Components are gtk::Widgets"). Rather than one binding per
// primitive, a few generic host functions: make a primitive, set and get GObject properties by
// name (enums by nick, checked against the property's type), CSS classes, children, and events.
// GTK closures capture only a callback id and a `Weak<Bridge>`.
use std::rc::{Rc, Weak};

use gtk::glib::prelude::*;
use gtk::prelude::*;
use gtk::{gio, glib};

use super::{Bridge, Handle, add};
use crate::engine::{Args, Delivery, Host, HostError, Value};

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    add(host, weak, "widget", |b, args| {
        Ok(b.handles.insert(Handle::Widget(make(&args.string(0)?)?)).into())
    });
    add(host, weak, "set", |b, args| {
        let widget = b.widget(args.u32(0)?)?;
        set_property(b, widget.upcast_ref(), &args.string(1)?, args.get(2))?;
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
    add(host, weak, "connect", |b, args| {
        let widget = b.widget(args.u32(0)?)?;
        let connection = connect(b, &widget, &args.string(1)?, args.u32(2)?)?;
        Ok(b.handles.insert(connection).into())
    });
    add(host, weak, "emit", |b, args| emit(b, &args));
    // inspect(widget): its tree as plain values, for tests.
    add(host, weak, "inspect", |b, args| Ok(inspect(&b.widget(args.u32(0)?)?)));
}

/// `{ type, classes, visible, text, children }` for `widget` and everything under it; `text` is a
/// label's text, else null.
fn inspect(widget: &gtk::Widget) -> Value {
    let mut children = Vec::new();
    let mut child = widget.first_child();
    while let Some(c) = child {
        children.push(inspect(&c));
        child = c.next_sibling();
    }
    let classes: Vec<String> = widget.css_classes().iter().map(ToString::to_string).collect();
    let text = widget.downcast_ref::<gtk::Label>().map(|l| l.text().to_string());
    Value::object([
        ("type", widget.type_().name().into()),
        ("classes", classes.into()),
        ("visible", widget.is_visible().into()),
        ("text", text.into()),
        ("children", Value::Array(children)),
    ])
}

impl Bridge {
    pub fn widget(&self, id: u32) -> Result<gtk::Widget, HostError> {
        self.handles.widget(id).ok_or_else(|| HostError::invalid(format!("no widget {id}")))
    }
}

// The primitives' GTK widgets, by the names the JS layer uses.
fn make(kind: &str) -> Result<gtk::Widget, HostError> {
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
        other => return Err(HostError::invalid(format!("no widget type '{other}'"))),
    })
}

fn property_spec(object: &glib::Object, name: &str) -> Result<glib::ParamSpec, HostError> {
    let canonical = name.replace('_', "-");
    object
        .find_property(&canonical)
        .ok_or_else(|| HostError::invalid(format!("{} has no property '{name}'", object.type_())))
}

fn set_property(
    b: &Bridge,
    object: &glib::Object,
    name: &str,
    value: &Value,
) -> Result<(), HostError> {
    let spec = property_spec(object, name)?;
    check_popover_shown(object, spec.name(), value)?;
    // glib-rs panics on a read-only or construct-only property; a bug in the JS layer is a TypeError.
    let flags = spec.flags();
    if !flags.contains(glib::ParamFlags::WRITABLE)
        || flags.contains(glib::ParamFlags::CONSTRUCT_ONLY)
    {
        return Err(HostError::invalid(format!("{}.{name} can't be set", object.type_())));
    }
    let converted = to_gvalue(b, spec.value_type(), value).map_err(|expected| {
        HostError::invalid(format!(
            "{}.{name}: expected {expected}, got {}",
            object.type_(),
            value.kind()
        ))
    })?;
    object.set_property_from_value(spec.name(), &converted);
    Ok(())
}

// GTK crashes showing a popover whose anchor isn't in a shown window.
fn check_popover_shown(object: &glib::Object, name: &str, value: &Value) -> Result<(), HostError> {
    let Some(popover) = object.downcast_ref::<gtk::Popover>() else { return Ok(()) };
    let anchor_shown = popover.parent().is_some_and(|p| p.is_mapped());
    if name == "visible" && value.as_bool() == Some(true) && !anchor_shown {
        return Err(HostError::invalid("a popover shows only on a shown widget"));
    }
    Ok(())
}

// A plain value as the property type `ty`; Err names what was expected.
fn to_gvalue(b: &Bridge, ty: glib::Type, value: &Value) -> Result<glib::Value, String> {
    let wrong = |what: &str| what.to_owned();
    Ok(match ty {
        t if t == glib::Type::BOOL => {
            value.as_bool().ok_or_else(|| wrong("true or false"))?.to_value()
        }
        t if t == glib::Type::I32 => value
            .as_i64()
            .and_then(|n| i32::try_from(n).ok())
            .ok_or_else(|| wrong("a whole number"))?
            .to_value(),
        t if t == glib::Type::U32 => value
            .as_i64()
            .and_then(|n| u32::try_from(n).ok())
            .ok_or_else(|| wrong("a whole number"))?
            .to_value(),
        t if t == glib::Type::F32 => {
            (value.as_f64().ok_or_else(|| wrong("a number"))? as f32).to_value()
        }
        t if t == glib::Type::F64 => value.as_f64().ok_or_else(|| wrong("a number"))?.to_value(),
        t if t == glib::Type::STRING => match value {
            Value::Null => None::<String>.to_value(),
            v => v.as_str().ok_or_else(|| wrong("a string"))?.to_value(),
        },
        t if t.is_a(glib::Type::ENUM) => {
            let class = glib::EnumClass::with_type(t).ok_or_else(|| wrong("an enum"))?;
            let nicks = || {
                class
                    .values()
                    .iter()
                    .map(|v| format!("'{}'", v.nick().replace('-', "_")))
                    .collect::<Vec<_>>()
                    .join(", ")
            };
            let nick = value
                .as_str()
                .map(|s| s.replace('_', "-"))
                .ok_or_else(|| format!("one of {}", nicks()))?;
            class.to_value_by_nick(&nick).ok_or_else(|| format!("one of {}", nicks()))?
        }
        t if t.is_a(gio::File::static_type()) => {
            let path = value.as_str().ok_or_else(|| wrong("a path or URI"))?;
            let file = if path.contains("://") {
                gio::File::for_uri(path)
            } else {
                gio::File::for_path(path)
            };
            file.to_value()
        }
        t if t.is_a(gtk::Widget::static_type()) => match value {
            Value::Null => None::<gtk::Widget>.to_value(),
            v => {
                let id = v
                    .as_i64()
                    .and_then(|n| u32::try_from(n).ok())
                    .ok_or_else(|| wrong("a widget"))?;
                b.widget(id).map_err(|e| e.message)?.to_value()
            }
        },
        t => return Err(format!("a value of a type the bridge doesn't convert ({t})")),
    })
}

fn get_property(object: &glib::Object, name: &str) -> Result<Value, HostError> {
    let spec = property_spec(object, name)?;
    if !spec.flags().contains(glib::ParamFlags::READABLE) {
        return Err(HostError::invalid(format!("{}.{name} can't be read", object.type_())));
    }
    let value = object.property_value(spec.name());
    Ok(match spec.value_type() {
        t if t == glib::Type::BOOL => value.get::<bool>().ok().into(),
        t if t == glib::Type::I32 => value.get::<i32>().ok().into(),
        t if t == glib::Type::U32 => value.get::<u32>().ok().into(),
        t if t == glib::Type::F32 => value.get::<f32>().ok().map(f64::from).into(),
        t if t == glib::Type::F64 => value.get::<f64>().ok().into(),
        t if t == glib::Type::STRING => value.get::<Option<String>>().ok().flatten().into(),
        t if t.is_a(glib::Type::ENUM) => {
            glib::EnumValue::from_value(&value).map(|(_, v)| v.nick().replace('-', "_")).into()
        }
        t if t.is_a(gio::File::static_type()) => {
            value.get::<Option<gio::File>>().ok().flatten().map(|f| f.uri().to_string()).into()
        }
        t => return Err(HostError::invalid(format!("can't read {name} ({t})"))),
    })
}

// Puts `child` right after `after` (first when None) in the box `parent`, whether or not it's a
// child yet. A popover goes on any widget, its anchor.
fn place(
    parent: &gtk::Widget,
    child: &gtk::Widget,
    after: Option<&gtk::Widget>,
) -> Result<(), HostError> {
    if child.is::<gtk::Popover>() {
        if child.parent().as_ref() != Some(parent) {
            unparent(child);
            child.set_parent(parent);
        }
        return Ok(());
    }
    let parent = parent
        .downcast_ref::<gtk::Box>()
        .ok_or_else(|| HostError::invalid("children go in a box"))?;
    if child.parent().as_ref() != Some(parent.upcast_ref()) {
        unparent(child);
        parent.insert_child_after(child, after);
    } else if child.prev_sibling().as_ref() != after {
        parent.reorder_child_after(child, after);
    }
    Ok(())
}

/// Takes `child` out of whatever holds it, through the parent's own API where it keeps state.
pub fn unparent(child: &gtk::Widget) {
    let Some(parent) = child.parent() else { return };
    // A popover is attached to its anchor, not a child in the anchor's own slot.
    if let Some(popover) = child.downcast_ref::<gtk::Popover>() {
        // Ends its grab through GTK before it loses its anchor.
        popover.popdown();
        popover.unparent();
    } else if let Some(container) = parent.downcast_ref::<gtk::Box>() {
        container.remove(child);
    } else if let Some(button) = parent.downcast_ref::<gtk::Button>() {
        button.set_child(None::<&gtk::Widget>);
    } else if let Some(window) = parent.downcast_ref::<gtk::Window>() {
        window.set_child(None::<&gtk::Widget>);
    } else if let Some(popover) = parent.downcast_ref::<gtk::Popover>() {
        popover.set_child(None::<&gtk::Widget>);
    } else if let Some(scroll) = parent.downcast_ref::<gtk::ScrolledWindow>() {
        scroll.set_child(None::<&gtk::Widget>);
    } else if let Some(viewport) = parent.downcast_ref::<gtk::Viewport>() {
        // A scrolled window wraps a child that doesn't scroll itself in a viewport.
        if let Some(scroll) = viewport.parent().and_downcast::<gtk::ScrolledWindow>() {
            scroll.set_child(None::<&gtk::Widget>);
        } else {
            viewport.set_child(None::<&gtk::Widget>);
        }
    } else if let Some(center) = parent.downcast_ref::<gtk::CenterBox>() {
        for (slot, set) in [
            (
                center.start_widget(),
                gtk::CenterBox::set_start_widget as fn(&gtk::CenterBox, Option<&gtk::Widget>),
            ),
            (center.center_widget(), gtk::CenterBox::set_center_widget),
            (center.end_widget(), gtk::CenterBox::set_end_widget),
        ] {
            if slot.as_ref() == Some(child) {
                set(center, None);
            }
        }
    } else {
        child.unparent();
    }
}

// The events the JS layer listens to, each delivered to `callback`:
// - `clicked`: a button's primary click, which keyboard activation also emits;
// - `click`: a mouse button released inside the widget, with the button number;
// - `scroll`: a discrete scroll step, as `{ dx, dy }`;
// - `hover`: `true` as the pointer enters, `false` as it leaves;
// - `notify::<prop>`: the property changed.
fn connect(
    b: &Rc<Bridge>,
    widget: &gtk::Widget,
    event: &str,
    callback: u32,
) -> Result<Handle, HostError> {
    let send = sender(b, callback);
    if let Some(prop) = event.strip_prefix("notify::") {
        let canonical = property_spec(widget.upcast_ref(), prop)?.name().to_owned();
        let id = widget.connect_notify_local(Some(&canonical), move |_, _| send(Value::Null));
        return Ok(Handle::Signal(widget.clone().upcast(), id));
    }
    let controller: gtk::EventController = match event {
        "clicked" => {
            let button = widget
                .downcast_ref::<gtk::Button>()
                .ok_or_else(|| HostError::invalid("clicked: not a button"))?;
            let id = button.connect_clicked(move |_| send(Value::Null));
            return Ok(Handle::Signal(button.clone().upcast(), id));
        }
        "click" => {
            let gesture = gtk::GestureClick::builder().button(0).build();
            gesture.connect_released(move |g, _, x, y| {
                if g.widget().is_some_and(|w| w.contains(x, y)) {
                    send(g.current_button().into());
                }
            });
            gesture.upcast()
        }
        "scroll" => {
            let scroll = gtk::EventControllerScroll::new(
                gtk::EventControllerScrollFlags::BOTH_AXES
                    | gtk::EventControllerScrollFlags::DISCRETE,
            );
            scroll.connect_scroll(move |_, dx, dy| {
                send(Value::object([("dx", dx.into()), ("dy", dy.into())]));
                glib::Propagation::Stop
            });
            scroll.upcast()
        }
        "hover" => {
            let motion = gtk::EventControllerMotion::new();
            let leave = send.clone();
            motion.connect_enter(move |_, _, _| send(true.into()));
            motion.connect_leave(move |_| leave(false.into()));
            motion.upcast()
        }
        other => return Err(HostError::invalid(format!("no event '{other}'"))),
    };
    widget.add_controller(controller.clone());
    Ok(Handle::Controller(widget.clone(), controller))
}

fn sender(b: &Rc<Bridge>, callback: u32) -> Rc<dyn Fn(Value)> {
    let weak = Rc::downgrade(b);
    Rc::new(move |payload| {
        if let Some(bridge) = weak.upgrade() {
            bridge.deliver(Delivery::new(callback, "event", payload));
        }
    })
}

// emit(widget, event): what a user would do, for tests: `clicked` on a button.
fn emit(b: &Bridge, args: &Args) -> Result<Value, HostError> {
    let widget = b.widget(args.u32(0)?)?;
    match args.string(1)?.as_str() {
        "clicked" => widget
            .downcast_ref::<gtk::Button>()
            .ok_or_else(|| HostError::invalid("not a button"))?
            .emit_clicked(),
        other => return Err(HostError::invalid(format!("can't emit '{other}'"))),
    }
    Ok(Value::Null)
}
