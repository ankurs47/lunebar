// The widget events the JS layer listens to, and `emit` for tests. GTK closures capture only a
// callback id and a `Weak<Bridge>`.
use std::rc::Rc;

use gtk::gdk;
use gtk::glib;
use gtk::prelude::*;

use super::properties::property_spec;
use super::{Bridge, Handle};
use crate::engine::{Args, Delivery, HostError, Value};

// Each delivered to `callback`:
// - `clicked`: a button's primary click, which keyboard activation also emits;
// - `click`: a mouse button released inside the widget, with the button number;
// - `scroll`: a discrete scroll step, as `{ dx, dy }`;
// - `hover`: `true` as the pointer enters, `false` as it leaves;
// - `hold`: `true` as a button or touch goes down on the widget, `false` as it comes up;
// - `change`: a scale moved by the user, with its new value;
// - `toggle`: a switch flipped by the user, with the state asked for (not applied: JS follows);
// - `select`: a day picked on a calendar, as `'YYYY-MM-DD'`;
// - `notify::<prop>`: the property changed (dotted names reach into object properties).
pub(super) fn connect(
    b: &Rc<Bridge>,
    widget: &gtk::Widget,
    event: &str,
    callback: u32,
) -> Result<Handle, HostError> {
    let send = sender(b, callback);
    if let Some(prop) = event.strip_prefix("notify::") {
        let (object, spec) = property_spec(widget.upcast_ref(), prop)?;
        let id = object.connect_notify_local(Some(spec.name()), move |_, _| send(Value::Null));
        return Ok(Handle::Signal(object, id));
    }
    if let Some(handle) = connect_signal(widget, event, &send)? {
        return Ok(handle);
    }
    let controller = controller(event, send)?;
    widget.add_controller(controller.clone());
    Ok(Handle::Controller(widget.clone(), controller))
}

type Send = Rc<dyn Fn(Value)>;

fn not_a(what: &str, event: &str) -> HostError {
    HostError::invalid(format!("{event}: not a {what}"))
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
            let button =
                widget.downcast_ref::<gtk::Button>().ok_or_else(|| not_a("button", event))?;
            button.connect_clicked(move |_| send(Value::Null))
        }
        "change" => {
            let scale = widget.downcast_ref::<gtk::Range>().ok_or_else(|| not_a("scale", event))?;
            scale.connect_change_value(move |range, _, value| {
                let adjustment = range.adjustment();
                let top = adjustment.upper() - adjustment.page_size();
                send(value.clamp(adjustment.lower(), top.max(adjustment.lower())).into());
                glib::Propagation::Proceed
            })
        }
        "toggle" => {
            let switch =
                widget.downcast_ref::<gtk::Switch>().ok_or_else(|| not_a("switch", event))?;
            // Setting `state` then `active` from JS asks for the state it already has: not a toggle.
            switch.connect_state_set(move |s, active| {
                if active != s.state() {
                    send(active.into());
                }
                glib::Propagation::Stop
            })
        }
        "select" => {
            let calendar =
                widget.downcast_ref::<gtk::Calendar>().ok_or_else(|| not_a("calendar", event))?;
            calendar.connect_day_selected(move |c| send(date_text(&c.date()).into()))
        }
        _ => return Ok(None),
    };
    Ok(Some(Handle::Signal(widget.clone().upcast(), id)))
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

fn sender(b: &Rc<Bridge>, callback: u32) -> Send {
    let weak = Rc::downgrade(b);
    Rc::new(move |payload| {
        if let Some(bridge) = weak.upgrade() {
            bridge.deliver(Delivery::new(callback, "event", payload));
        }
    })
}

pub(super) fn date_text(date: &glib::DateTime) -> String {
    format!("{:04}-{:02}-{:02}", date.year(), date.month(), date.day_of_month())
}

// emit(widget, event, value): what a user would do, for tests: `clicked` on a button, `toggle` on a
// switch, `change` to `value` on a scale, `select` the day `value` on a calendar.
pub(super) fn emit(b: &Bridge, args: &Args) -> Result<Value, HostError> {
    let widget = b.widget(args.u32(0)?)?;
    let event = args.string(1)?;
    match event.as_str() {
        "clicked" => {
            widget
                .downcast_ref::<gtk::Button>()
                .ok_or_else(|| not_a("button", &event))?
                .emit_clicked();
        }
        "toggle" => {
            let switch =
                widget.downcast_ref::<gtk::Switch>().ok_or_else(|| not_a("switch", &event))?;
            switch.set_active(!switch.is_active());
        }
        "change" => {
            let scale =
                widget.downcast_ref::<gtk::Range>().ok_or_else(|| not_a("scale", &event))?;
            let value = args.f64(2)?;
            scale.emit_by_name::<bool>("change-value", &[&gtk::ScrollType::Jump, &value]);
        }
        "select" => {
            let calendar =
                widget.downcast_ref::<gtk::Calendar>().ok_or_else(|| not_a("calendar", &event))?;
            calendar.set_date(&super::methods::parse_date(&args.string(2)?)?);
        }
        other => return Err(HostError::invalid(format!("can't emit '{other}'"))),
    }
    Ok(Value::Null)
}
