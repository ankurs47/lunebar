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
        let s = u32::try_from(args.i64(0)?.max(0)).unwrap_or(u32::MAX);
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
            glib::idle_add_local_full(glib::Priority::from(priority), move || {
                fire();
                glib::ControlFlow::Break
            })
        })
        .into())
    });
    // format_time(format, unix_us, timezone): `GLib.DateTime.format` of that instant, in the IANA
    // `timezone`, or local time when it's null.
    host.add("format_time", |args| {
        let format = args.string(0)?;
        let zone = args.opt_string(2)?;
        Ok(format_time(&format, args.i64(1)?, zone.as_deref())?.into())
    });
}

fn format_time(format: &str, unix_us: i64, zone: Option<&str>) -> Result<String, HostError> {
    let zone = match zone {
        Some(name) => glib::TimeZone::from_identifier(Some(name))
            .ok_or_else(|| HostError::invalid(format!("unknown time zone '{name}'")))?,
        None => glib::TimeZone::local(),
    };
    let time = glib::DateTime::from_unix_utc(unix_us.div_euclid(1_000_000))
        .and_then(|t| t.add(glib::TimeSpan::from_microseconds(unix_us.rem_euclid(1_000_000))))
        .and_then(|t| t.to_timezone(&zone))
        .map_err(|e| HostError::invalid(format!("time out of range: {e}")))?;
    let text =
        time.format(format).map_err(|_| HostError::invalid(format!("bad format '{format}'")))?;
    Ok(text.into())
}

// A one-shot source delivering `event` to `callback`; its handle is forgotten when it fires, so
// freeing it afterwards doesn't remove a source that's gone. `attach` runs `fire` once.
fn once(
    b: &Rc<Bridge>,
    callback: u32,
    attach: impl FnOnce(Box<dyn Fn()>) -> glib::SourceId,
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn formats_an_instant_in_a_zone() {
        // 2026-01-02 10:42:07.5 UTC.
        let us = 1_767_350_527_500_000;
        assert_eq!(format_time("%F %T", us, Some("UTC")).as_deref(), Ok("2026-01-02 10:42:07"));
        assert_eq!(format_time("%H:%M", us, Some("Asia/Kolkata")).as_deref(), Ok("16:12"));
        assert!(format_time("%H", us, Some("Mars/Olympus")).is_err());
    }
}
