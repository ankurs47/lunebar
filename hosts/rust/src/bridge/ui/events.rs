// The widget events the JS layer listens to, and `emit` for tests. GTK closures capture only a
// callback id and a `Weak<Bridge>`.
use std::rc::Rc;

use gtk::gdk;
use gtk::glib;
use gtk::prelude::*;

use super::super::guards::{Controller, Signal};
use super::super::{Bridge, Events, Handle};
use super::properties::property_spec;
use crate::value::{HostError, Value};

// Each delivered to `callback`:
// - `clicked`: a button's primary click, which keyboard activation also emits;
// - `click`: a mouse button released inside the widget, with the button number;
// - `scroll`: a discrete scroll step, as `{ dx, dy }`;
// - `hover`: `true` as the pointer enters, `false` as it leaves;
// - `hold`: `true` as a button or touch goes down on the widget, `false` as it comes up;
// - `change`: a scale moved by the user, with its new value;
// - `toggle`: a switch flipped by the user, with the state asked for (not applied: JS follows);
// - `input`: an entry's text changed, with the text (setting `text` from JS emits it too);
// - `submit`: Enter in an entry, with its text;
// - `notify::<prop>`: the property changed (dotted names reach into object properties).
pub(super) fn connect(
    widget: &gtk::Widget,
    event: &str,
    events: &Events,
) -> Result<Handle, HostError> {
    let send: Send = Rc::new(events.to("event"));
    if let Some(prop) = event.strip_prefix("notify::") {
        let (object, spec) = property_spec(widget.upcast_ref(), prop)?;
        let id = object.connect_notify_local(Some(spec.name()), move |_, _| send(Value::Null));
        return Ok(Handle::new(Signal::new(object, id)));
    }
    if let Some(handle) = connect_signal(widget, event, &send)? {
        return Ok(handle);
    }
    let controller = controller(event, send)?;
    widget.add_controller(controller.clone());
    Ok(Handle::new(Controller(widget.clone(), controller)))
}

type Send = Rc<dyn Fn(Value)>;

/// `widget` as the `what` (a `T`) that `event` needs.
fn widget_as<'a, T: IsA<gtk::Widget>>(
    widget: &'a gtk::Widget,
    what: &str,
    event: &str,
) -> Result<&'a T, HostError> {
    widget.downcast_ref().ok_or_else(|| HostError::invalid(format!("{event}: not a {what}")))
}

// The events that are a widget's own signals; None for the rest.
fn connect_signal(
    widget: &gtk::Widget,
    event: &str,
    send: &Send,
) -> Result<Option<Handle>, HostError> {
    let send = send.clone();
    let id = match event {
        "clicked" => {
            let button = widget_as::<gtk::Button>(widget, "button", event)?;
            button.connect_clicked(move |_| send(Value::Null))
        }
        "change" => {
            let scale = widget_as::<gtk::Range>(widget, "scale", event)?;
            scale.connect_change_value(move |range, _, value| {
                let adjustment = range.adjustment();
                let top = adjustment.upper() - adjustment.page_size();
                send(value.clamp(adjustment.lower(), top.max(adjustment.lower())).into());
                glib::Propagation::Proceed
            })
        }
        "toggle" => {
            let switch = widget_as::<gtk::Switch>(widget, "switch", event)?;
            // Setting `state` then `active` from JS asks for the state it already has: not a toggle.
            switch.connect_state_set(move |s, active| {
                if active != s.state() {
                    send(active.into());
                }
                glib::Propagation::Stop
            })
        }
        "input" => widget_as::<gtk::Entry>(widget, "entry", event)?
            .connect_changed(move |e| send(e.text().as_str().into())),
        "submit" => widget_as::<gtk::Entry>(widget, "entry", event)?
            .connect_activate(move |e| send(e.text().as_str().into())),
        _ => return Ok(None),
    };
    Ok(Some(Handle::new(Signal::new(widget.clone().upcast(), id))))
}

fn controller(event: &str, send: Send) -> Result<gtk::EventController, HostError> {
    Ok(match event {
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
        "hold" => hold(send),
        other => return Err(HostError::invalid(format!("no event '{other}'"))),
    })
}

// Watches presses in the capture phase, before the widget's own gestures can claim them.
fn hold(send: Send) -> gtk::EventController {
    let legacy = gtk::EventControllerLegacy::new();
    legacy.set_propagation_phase(gtk::PropagationPhase::Capture);
    legacy.connect_event(move |_, event| {
        match event.event_type() {
            gdk::EventType::ButtonPress | gdk::EventType::TouchBegin => send(true.into()),
            gdk::EventType::ButtonRelease
            | gdk::EventType::TouchEnd
            | gdk::EventType::TouchCancel
            // A drag cut short (a popover closing, another grab) ends the hold too.
            | gdk::EventType::GrabBroken => send(false.into()),
            _ => {}
        }
        glib::Propagation::Proceed
    });
    legacy.upcast()
}

// emit(widget, event, value): what a user would do, for tests: `clicked` on a button, `toggle` on a
// switch, `change` to `value` on a scale, `input` of the text `value` in an entry, `submit` (Enter)
// in an entry.
pub(super) fn emit(
    b: &Bridge,
    widget: u32,
    event: &str,
    value: &Value,
) -> Result<Value, HostError> {
    let widget = b.widget(widget)?;
    match event {
        "clicked" => widget_as::<gtk::Button>(&widget, "button", event)?.emit_clicked(),
        "toggle" => {
            let switch = widget_as::<gtk::Switch>(&widget, "switch", event)?;
            switch.set_active(!switch.is_active());
        }
        "change" => {
            let scale = widget_as::<gtk::Range>(&widget, "scale", event)?;
            let value = value.as_f64().ok_or_else(|| {
                HostError::invalid(format!("argument 3: expected a number, got {}", value.kind()))
            })?;
            scale.emit_by_name::<bool>("change-value", &[&gtk::ScrollType::Jump, &value]);
        }
        "input" => {
            let text = value.as_str().ok_or_else(|| {
                HostError::invalid(format!("argument 3: expected a string, got {}", value.kind()))
            })?;
            widget_as::<gtk::Entry>(&widget, "entry", event)?.set_text(text);
        }
        "submit" => widget_as::<gtk::Entry>(&widget, "entry", event)?.emit_activate(),
        other => return Err(HostError::invalid(format!("can't emit '{other}'"))),
    }
    Ok(Value::Null)
}
