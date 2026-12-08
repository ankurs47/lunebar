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
    Snapshot {
        logind: v.get("logind").as_bool().unwrap_or(true),
        profile: v.string("profile"),
        profiles: v.strings("profiles"),
        degraded: v.string("degraded"),
    }
}
