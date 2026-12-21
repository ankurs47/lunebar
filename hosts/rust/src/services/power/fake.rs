// A power backend for tests and `lunebar --test`: the test sets the snapshot and reads back what
// was followed and asked for. A profile asked for and staying awake are applied, as the daemon and
// compositor would confirm them; an action is recorded and succeeds.
use super::{Action, Backend, Can, Snapshot};
use crate::services::core::source::{FakeSource, Write};
use crate::value::Value;

/// Its requests are the profiles asked for, the actions taken, by name (`power_off`), and
/// `stay_awake on` or `off`.
pub type Fake = FakeSource<Snapshot, bool, String>;

impl Backend for Fake {
    fn set_profile(&self, profile: &str) -> Write {
        self.record(profile.to_owned());
        self.update(|s| s.profile = Some(profile.to_owned()));
        Box::pin(std::future::ready(Ok(())))
    }

    fn stay_awake(&self, on: bool) {
        self.record(format!("stay_awake {}", if on { "on" } else { "off" }));
        self.update(|s| s.stay_awake = on);
    }

    fn act(&self, action: Action) -> Write {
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

/// A snapshot from a test's plain object: `{ logind, profile, profiles, degraded, can,
/// stay_awake }`; `can` allows everything unless given.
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
        stay_awake: v.get("stay_awake").as_bool().unwrap_or(false),
    }
}

/// A holder that holds nothing, for tests of what doesn't touch staying awake.
#[cfg(test)]
pub struct NoAwake;

#[cfg(test)]
impl super::StayAwake for NoAwake {
    fn wanted(&self) -> bool {
        false
    }

    fn set(&self, _on: bool) {}
}
