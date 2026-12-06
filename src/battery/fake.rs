// A battery backend for tests and `lunebar --test`: the test sets the snapshot and reads back
// whether it's followed.
use std::cell::{Cell, RefCell};
use std::rc::Rc;

use super::{Backend, Device, Snapshot};
use crate::engine::Value;

#[derive(Default)]
pub struct Fake {
    snapshot: RefCell<Snapshot>,
    follow: Cell<bool>,
    on_change: RefCell<Option<Rc<dyn Fn()>>>,
}

impl Fake {
    /// Replaces the snapshot, as if UPower sent it.
    pub fn set(&self, snapshot: Snapshot) {
        *self.snapshot.borrow_mut() = snapshot;
        let on_change = self.on_change.borrow().clone();
        if let Some(f) = on_change {
            f();
        }
    }

    pub fn following(&self) -> bool {
        self.follow.get()
    }
}

impl Backend for Fake {
    fn listen(&self, on_change: Rc<dyn Fn()>) {
        *self.on_change.borrow_mut() = Some(on_change);
    }

    fn follow(&self, follow: bool) {
        self.follow.set(follow);
    }

    fn snapshot(&self) -> Snapshot {
        self.snapshot.borrow().clone()
    }
}

/// A snapshot from a test's plain object: `{ on_battery, display, devices }`, devices with the
/// field names of `Device` (`display: null` for UPower not running).
pub fn snapshot_of(v: &Value) -> Snapshot {
    let devices = match v.get("devices") {
        Value::Array(items) => items.iter().map(device_of).collect(),
        _ => Vec::new(),
    };
    Snapshot {
        on_battery: v.get("on_battery").as_bool().unwrap_or(false),
        display: Some(v.get("display")).filter(|d| !d.is_null()).map(device_of),
        devices,
    }
}

fn device_of(v: &Value) -> Device {
    let string = |key| v.get(key).as_str().map(str::to_owned);
    let number = |key| v.get(key).as_f64().unwrap_or(f64::NAN);
    Device {
        id: string("id").unwrap_or_default(),
        kind: known(v.get("kind").as_str(), KINDS, "battery"),
        present: v.get("present").as_bool().unwrap_or(true),
        name: string("name"),
        percent: number("percent"),
        state: known(v.get("state").as_str(), STATES, "unknown"),
        time_to_empty: number("time_to_empty"),
        time_to_full: number("time_to_full"),
        rate: number("rate"),
        icon: string("icon"),
    }
}

const KINDS: &[&str] =
    &["battery", "line_power", "mouse", "keyboard", "headset", "headphones", "phone", "unknown"];
const STATES: &[&str] = &["charging", "discharging", "full", "not_charging", "empty", "unknown"];

// The static name `given` matches, else `default`.
fn known(given: Option<&str>, names: &[&'static str], default: &'static str) -> &'static str {
    given.and_then(|g| names.iter().find(|n| **n == g)).copied().unwrap_or(default)
}
