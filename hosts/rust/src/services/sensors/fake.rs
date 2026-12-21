// A sensors backend for tests and `lunebar --test`: the test sets the readings and reads back
// whether they're followed. `set_interval` is recorded.
use std::time::Duration;

use super::{Backend, Kind, Reading, Snapshot};
use crate::services::core::source::FakeSource;
use crate::value::Value;

/// Its requests are the intervals set, in seconds.
pub type Fake = FakeSource<Snapshot, bool, f64>;

impl Backend for Fake {
    fn set_interval(&self, every: Duration) {
        self.record(every.as_secs_f64());
    }
}

/// A snapshot from a test's plain object: `{ readings: [{ id, chip, label, kind, value, high,
/// critical }] }`, `kind` one of `Kind`'s names.
pub fn snapshot_of(v: &Value) -> Snapshot {
    Snapshot { readings: v.get("readings").items().iter().map(reading_of).collect() }
}

fn reading_of(v: &Value) -> Reading {
    let kinds = [Kind::Temperature, Kind::Fan, Kind::Voltage, Kind::Current, Kind::Power];
    let kind = v.get("kind").as_str();
    Reading {
        id: v.string("id").unwrap_or_default(),
        chip: v.string("chip").unwrap_or_default(),
        label: v.string("label").unwrap_or_default(),
        kind: kinds.into_iter().find(|k| Some(k.name()) == kind).unwrap_or_default(),
        value: v.get("value").as_f64().unwrap_or(0.0),
        high: v.get("high").as_f64(),
        critical: v.get("critical").as_f64(),
    }
}
