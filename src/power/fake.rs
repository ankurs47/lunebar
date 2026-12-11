// A power backend for tests and `lunebar --test`: the test sets the snapshot and reads back what
// was followed and asked for. A profile asked for is applied, as the daemon would confirm it; an
// action is recorded and succeeds.
use super::{Action, Backend, Can, Outcome, Snapshot};
use crate::engine::Value;
use crate::source::FakeSource;

/// Its requests are the profiles asked for and the actions taken, by name (`power_off`).
pub type Fake = FakeSource<Snapshot, bool, String>;

impl Backend for Fake {
    fn set_profile(&self, profile: &str, done: Box<dyn FnOnce(bool)>) {
        self.record(profile.to_owned());
        self.update(|s| s.profile = Some(profile.to_owned()));
        done(true);
    }

    fn act(&self, action: Action) -> Outcome {
        self.record(name(action).to_owned());
        Box::pin(std::future::ready(Ok(())))
    }
}

fn name(action: Action) -> &'static str {
    match action {
        Action::Lock => "lock",
        Action::Suspend => "suspend",
        Action::Hibernate => "hibernate",
        Action::Reboot => "reboot",
        Action::PowerOff => "power_off",
    }
}

/// A snapshot from a test's plain object: `{ logind, profile, profiles, degraded, can }`; `can`
/// allows everything unless given.
pub fn snapshot_of(v: &Value) -> Snapshot {
    let can = v.get("can");
    let allows = |name| can.get(name).as_bool().unwrap_or(true);
    Snapshot {
        logind: v.get("logind").as_bool().unwrap_or(true),
        profile: v.string("profile"),
        profiles: v.strings("profiles"),
        degraded: v.string("degraded"),
        can: Can {
            suspend: allows("suspend"),
            hibernate: allows("hibernate"),
            reboot: allows("reboot"),
            power_off: allows("power_off"),
        },
    }
}
