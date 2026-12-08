// A power backend for tests and `lunebar --test`: the test sets the snapshot and reads back what
// was followed and asked for. A profile asked for is applied, as the daemon would confirm it.
use super::{Backend, Snapshot};
use crate::engine::Value;
use crate::source::FakeSource;

/// Its requests are the profiles asked for.
pub type Fake = FakeSource<Snapshot, bool, String>;

impl Backend for Fake {
    fn set_profile(&self, profile: &str, done: Box<dyn FnOnce(bool)>) {
        self.record(profile.to_owned());
        self.update(|s| s.profile = Some(profile.to_owned()));
        done(true);
    }
}

/// A snapshot from a test's plain object: `{ logind, profile, profiles, degraded }`.
pub fn snapshot_of(v: &Value) -> Snapshot {
    let string = |key| v.get(key).as_str().map(str::to_owned);
    let profiles = match v.get("profiles") {
        Value::Array(items) => items.iter().filter_map(Value::as_str).map(str::to_owned).collect(),
        _ => Vec::new(),
    };
    Snapshot {
        logind: v.get("logind").as_bool().unwrap_or(true),
        profile: string("profile"),
        profiles,
        degraded: string("degraded"),
    }
}
