// A battery backend for tests and `lunebar --test`: the test sets the snapshot and reads back
// whether it's followed.
use super::{Device, Snapshot};
use crate::engine::Value;
use crate::source::FakeSource;

pub type Fake = FakeSource<Snapshot, bool>;

/// A snapshot from a test's plain object: `{ on_battery, display, devices }`, devices with the
/// field names of `Device` (`display: null` for UPower not running).
pub fn snapshot_of(v: &Value) -> Snapshot {
    Snapshot {
        on_battery: v.get("on_battery").as_bool().unwrap_or(false),
        display: Some(v.get("display")).filter(|d| !d.is_null()).map(device_of),
        devices: v.get("devices").items().iter().map(device_of).collect(),
    }
}

fn device_of(v: &Value) -> Device {
    let number = |key| v.get(key).as_f64().unwrap_or(f64::NAN);
    Device {
        id: v.string("id").unwrap_or_default(),
        kind: v.known("kind", KINDS, "battery"),
        present: v.get("present").as_bool().unwrap_or(true),
        name: v.string("name"),
        percent: number("percent"),
        state: v.known("state", STATES, "unknown"),
        time_to_empty: number("time_to_empty"),
        time_to_full: number("time_to_full"),
        rate: number("rate"),
        icon: v.string("icon"),
    }
}

const KINDS: &[&str] =
    &["battery", "line_power", "mouse", "keyboard", "headset", "headphones", "phone", "unknown"];
const STATES: &[&str] = &["charging", "discharging", "full", "not_charging", "empty", "unknown"];
