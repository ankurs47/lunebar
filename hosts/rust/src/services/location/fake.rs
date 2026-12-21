// A location backend for tests and `lunebar --test`: the test sets the snapshot and reads back
// whether it's followed.
use super::{Fix, Origin, Snapshot};
use crate::services::core::source::FakeSource;
use crate::value::Value;

pub type Fake = FakeSource<Snapshot, bool>;

/// A snapshot from a test's plain object, `{ latitude, longitude, accuracy, source }`; `null`
/// for no location.
pub fn snapshot_of(v: &Value) -> Snapshot {
    let origin = match v.get("source").as_str() {
        Some("time_zone") => Origin::TimeZone,
        _ => Origin::GeoClue,
    };
    Some(Fix {
        latitude: v.get("latitude").as_f64()?,
        longitude: v.get("longitude").as_f64()?,
        accuracy: v.get("accuracy").as_f64(),
        origin,
    })
}
