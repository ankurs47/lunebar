// Timers and idle callbacks on GLib's main loop, behind `setTimeout`, polls and the flush.
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::glib;

use super::{Bridge, Handle, add};
use crate::engine::{Delivery, Host, HostError, Value};

/// The reactive flush runs just before GTK draws: GDK_PRIORITY_REDRAW is HIGH_IDLE + 20.
const BEFORE_DRAW: i32 = 200 + 19;
/// G_PRIORITY_LOW: after everything else that's due.
const LOW: i32 = 300;

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    // timeout(ms, callback): once, after `ms` milliseconds.
    add(host, weak, "timeout", |b, args| {
        let ms = u64::try_from(args.i64(0)?.max(0)).unwrap_or(0);
        Ok(once(b, args.u32(1)?, |fire| {
            glib::timeout_add_local_once(Duration::from_millis(ms), fire)
        })
        .into())
    });
    // timeout_seconds(s, callback): once, on a whole second, woken together with the process's
    // other second timers.
    add(host, weak, "timeout_seconds", |b, args| {
        let s = u32::try_from(args.i64(0)?.max(0)).unwrap_or(0);
        Ok(once(b, args.u32(1)?, |fire| glib::timeout_add_seconds_local_once(s, fire)).into())
    });
    // idle(priority, callback): once, when the main loop gets to `priority`.
    add(host, weak, "idle", |b, args| {
        let priority = match args.string(0)?.as_str() {
            "before_draw" => BEFORE_DRAW,
            "low" => LOW,
            other => return Err(HostError::invalid(format!("idle: no priority '{other}'"))),
        };
        let callback = args.u32(1)?;
        Ok(once(b, callback, move |fire| {
            let mut fire = Some(fire);
            glib::idle_add_local_full(glib::Priority::from(priority), move || {
                if let Some(f) = fire.take() {
                    f();
                }
                glib::ControlFlow::Break
            })
        })
        .into())
    });
}

// A one-shot source delivering `event` to `callback`; its handle is forgotten when it fires, so
// freeing it afterwards doesn't remove a source that's gone.
fn once(
    b: &Rc<Bridge>,
    callback: u32,
    attach: impl FnOnce(Box<dyn FnOnce()>) -> glib::SourceId,
) -> u32 {
    let id = b.handles.reserve();
    let weak = Rc::downgrade(b);
    let source = attach(Box::new(move || {
        if let Some(bridge) = weak.upgrade() {
            bridge.handles.forget(id);
            bridge.deliver(Delivery::new(callback, "event", Value::Null));
        }
    }));
    b.handles.put(id, Handle::Timer(source));
    id
}
