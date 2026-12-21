// Timers and idle callbacks on GLib's main loop, behind `setTimeout`, polls and the flush; and
// resumes from suspend, which polls catch up on.
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::{gio, glib};

use super::bindings::time as host_time;
use super::guards::Timer;
use super::{Bridge, Events, Handle};
use crate::engine::Host;
use crate::platform::dbus::logind::Resumes;
use crate::value::{HostError, Value};

/// The reactive flush runs just before GTK draws: GDK_PRIORITY_REDRAW is HIGH_IDLE + 20.
const BEFORE_DRAW: i32 = 200 + 19;
/// G_PRIORITY_LOW: after everything else that's due.
const LOW: i32 = 300;

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    host_time::register(host, weak, Rc::new(Handlers));
}

struct Handlers;

impl host_time::Handlers for Handlers {
    fn timeout(
        &self,
        _: &Rc<Bridge>,
        ms: i64,
        coarse: bool,
        events: Events,
    ) -> Result<Handle, HostError> {
        let source = if coarse {
            let seconds =
                u32::try_from(ms.max(0).cast_unsigned().div_ceil(1000)).unwrap_or(u32::MAX);
            glib::timeout_add_seconds_local_once(seconds, fire(events))
        } else {
            glib::timeout_add_local_once(delay(ms), fire(events))
        };
        Ok(Handle::new(Timer::new(source)))
    }

    fn idle(&self, _: &Rc<Bridge>, priority: String, events: Events) -> Result<Handle, HostError> {
        let priority = match priority.as_str() {
            "before_draw" => BEFORE_DRAW,
            "low" => LOW,
            other => return Err(HostError::invalid(format!("no priority '{other}'"))),
        };
        let fire = fire(events);
        let source = glib::idle_add_local_full(glib::Priority::from(priority), move || {
            fire();
            glib::ControlFlow::Break
        });
        Ok(Handle::new(Timer::new(source)))
    }

    fn resumes(&self, b: &Rc<Bridge>, events: Events) -> Result<Handle, HostError> {
        let resumed = events.to("resumed");
        // A subscription has no token: freeing its handle drops the connecting.
        let connecting = b.buses.connection("system", &gio::Cancellable::new())?;
        Ok(Handle::new(Resumes::on(connecting, move || resumed(Value::Null))))
    }

    fn format_time(
        &self,
        _: &Rc<Bridge>,
        format: String,
        unix_us: i64,
        timezone: Option<String>,
    ) -> Result<Value, HostError> {
        Ok(format_time(&format, unix_us, timezone.as_deref())?.into())
    }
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

// A timer's firing: it ends, so its handle is forgotten and freeing it afterwards doesn't remove a
// source that's gone.
fn fire(events: Events) -> impl Fn() {
    move || events.end(Value::Null)
}

/// `ms` as a delay GLib can keep: it takes a u32 of milliseconds, so a longer one would wrap to a
/// short one.
fn delay(ms: i64) -> Duration {
    Duration::from_millis(u64::from(u32::try_from(ms.max(0)).unwrap_or(u32::MAX)))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_delay_is_clamped_to_what_glib_keeps() {
        let max = Duration::from_millis(u64::from(u32::MAX));
        assert_eq!(delay(-5), Duration::ZERO);
        assert_eq!(delay(1500), Duration::from_millis(1500));
        assert_eq!(delay(i64::from(u32::MAX) + 10), max, "no wrap to 9 ms");
        assert_eq!(delay(i64::MAX), max);
    }

    #[test]
    fn formats_an_instant_in_a_zone() {
        // 2026-01-02 10:42:07.5 UTC.
        let us = 1_767_350_527_500_000;
        assert_eq!(format_time("%F %T", us, Some("UTC")).as_deref(), Ok("2026-01-02 10:42:07"));
        assert_eq!(format_time("%H:%M", us, Some("Asia/Kolkata")).as_deref(), Ok("16:12"));
        assert!(format_time("%H", us, Some("Mars/Olympus")).is_err());
    }
}
