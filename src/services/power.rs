// `svc.power` (services.md): logind's presence as `available`, from a name watch that starts with
// the service; power-profiles-daemon's profile and logind's permissions in the `power` feed, the
// profile written through a coalescing setter; logind's actions as async methods; `stay_awake`
// outside any feed, held until written false.
use std::rc::{Rc, Weak};

use super::backed::Backed;
use super::feeds::Feeds;
use super::published::Published;
use super::setter::{Done, Setter};
use super::table::{Field, Kind, Table};
use super::{AsyncResult, Service, failed};
use crate::engine::{HostError, Value};
use crate::power::{Action, Backend, KNOWN_PROFILES, Snapshot};

static TABLE: Table = Table {
    name: "power",
    fields: &[
        Field::new("available", Kind::Value),
        Field::new("profile", Kind::Value).feed("power").writable(),
        Field::new("profiles", Kind::Value).feed("power"),
        Field::new("degraded", Kind::Value).feed("power"),
        Field::new("can", Kind::Value).feed("power"),
        Field::new("stay_awake", Kind::Value).writable(),
    ],
    async_methods: &["lock", "suspend", "hibernate", "reboot", "power_off"],
    ..Table::NONE
};

pub struct PowerService {
    backed: Rc<Backed<dyn Backend>>,
    setter: Rc<Setter<()>>,
}

impl PowerService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        Rc::new_cyclic(|weak: &Weak<Self>| Self {
            backed: Backed::new(&TABLE, backend, |feeds| feeds.running("power"), values),
            setter: Setter::new(sender(weak.clone())),
        })
    }

    /// Swaps the backend: tests fake the daemons with it.
    pub fn use_backend(&self, backend: Rc<dyn Backend>) {
        self.backed.use_backend(backend);
    }
}

impl Service for PowerService {
    fn published(&self) -> &Rc<Published> {
        self.backed.published()
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(self.backed.feeds())
    }

    fn call_async(&self, method: &str, _: &[Value]) -> AsyncResult {
        let Some(action) = action(method) else {
            return failed(HostError::invalid(format!("power: no async method '{method}'")));
        };
        if !self.backed.backend().snapshot().logind {
            return failed(HostError::invalid("power: unavailable"));
        }
        let lease = self.backed.feeds().acquire("power");
        let outcome = self.backed.backend().act(action);
        let method = method.to_owned();
        Box::pin(async move {
            let result = outcome.await;
            drop(lease);
            result
                .map(|()| Value::Null)
                .map_err(|e| crate::services::action_failed("power", &method, e))
        })
    }

    fn write(
        &self,
        list: Option<&str>,
        _: &Value,
        field: &str,
        value: &Value,
    ) -> Result<(), HostError> {
        match (list, field) {
            (None, "profile") => self.write_profile(value),
            (None, "stay_awake") => self.write_stay_awake(value),
            _ => Err(HostError::invalid(format!("power: {field} isn't writable"))),
        }
    }
}

impl PowerService {
    fn write_stay_awake(&self, value: &Value) -> Result<(), HostError> {
        let Some(on) = value.as_bool() else {
            return Err(HostError::invalid("power: stay_awake: true or false"));
        };
        if on != self.backed.backend().snapshot().stay_awake {
            self.backed.backend().stay_awake(on);
        }
        Ok(())
    }

    fn write_profile(&self, value: &Value) -> Result<(), HostError> {
        let snapshot = self.backed.backend().snapshot();
        // Before the first snapshot (a write that starts the feed), any profile the daemon knows.
        let offered: Vec<&str> = match snapshot.profiles.is_empty() {
            true => KNOWN_PROFILES.to_vec(),
            false => snapshot.profiles.iter().map(String::as_str).collect(),
        };
        let Some(profile) = value.as_str().filter(|p| offered.contains(p)) else {
            let offered = offered.join(", ");
            return Err(HostError::invalid(format!("power: profile: one of [{offered}]")));
        };
        self.backed.feeds().touch("power");
        let current = Value::from(snapshot.profile.as_deref());
        self.setter.write((), profile.into(), &current);
        Ok(())
    }
}

// The setter's sender: each coalesced write asks the current backend for the profile.
fn sender(weak: Weak<PowerService>) -> impl Fn(&(), &Value, Done) {
    move |_, value, done| {
        let Some(service) = weak.upgrade() else { return done() };
        let backend = service.backed.backend();
        backend.set_profile(value.as_str().unwrap_or(""), Box::new(move |_| done()));
    }
}

fn action(method: &str) -> Option<Action> {
    Some(match method {
        "lock" => Action::Lock,
        "suspend" => Action::Suspend,
        "hibernate" => Action::Hibernate,
        "reboot" => Action::Reboot,
        "power_off" => Action::PowerOff,
        _ => return None,
    })
}

// The fields' values in the table's order.
fn values(s: &Snapshot) -> Vec<Value> {
    let can = s.can;
    vec![
        s.logind.into(),
        s.profile.as_deref().into(),
        Value::Array(s.profiles.iter().map(|p| p.as_str().into()).collect()),
        s.degraded.as_deref().into(),
        Value::object([
            ("suspend", can.suspend.into()),
            ("hibernate", can.hibernate.into()),
            ("reboot", can.reboot.into()),
            ("power_off", can.power_off.into()),
        ]),
        s.stay_awake.into(),
    ]
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::power::Can;
    use crate::power::fake::Fake;
    use crate::testing::on_main_context;
    use crate::testing::typedefs::assert_typedefs_match;

    fn faked() -> (Rc<PowerService>, Rc<Fake>) {
        let fake = Rc::new(Fake::default());
        let service = PowerService::new(fake.clone());
        service.backed.feeds().set_linger(std::time::Duration::ZERO);
        fake.set(Snapshot {
            logind: true,
            profile: Some("balanced".into()),
            profiles: vec!["power-saver".into(), "balanced".into()],
            degraded: None,
            can: Can { suspend: true, reboot: true, ..Can::default() },
            stay_awake: false,
        });
        (service, fake)
    }

    fn settled(result: AsyncResult) -> Result<Value, HostError> {
        futures_util::FutureExt::now_or_never(result).expect("settled at once")
    }

    #[test]
    fn can_is_published_as_a_record() {
        let (service, _) = faked();
        let values = service.backed.published().values();
        let can = values.get("can");
        assert_eq!(*can.get("suspend"), Value::from(true));
        assert_eq!(*can.get("power_off"), Value::from(false));
    }

    #[test]
    fn actions_go_to_the_backend_and_others_fail() {
        on_main_context(|| {
            let (service, fake) = faked();
            settled(service.call_async("power_off", &[])).expect("powered off");
            settled(service.call_async("lock", &[])).expect("locked");
            assert!(settled(service.call_async("explode", &[])).is_err());
            assert_eq!(fake.take_requests(), ["power_off", "lock"]);
        });
    }

    #[test]
    fn actions_fail_without_logind() {
        on_main_context(|| {
            let (service, fake) = faked();
            fake.update(|s| s.logind = false);
            assert!(settled(service.call_async("suspend", &[])).is_err());
            assert!(fake.take_requests().is_empty());
        });
    }

    #[test]
    fn the_profile_and_logind_are_published_and_the_backend_follows_the_feed() {
        let (service, fake) = faked();
        let values = service.backed.published().values();
        assert_eq!(*values.get("available"), Value::from(true));
        assert_eq!(*values.get("profile"), Value::from("balanced"));
        assert!(!fake.following());
        let lease = service.backed.feeds().acquire("power");
        assert!(fake.following());
        drop(lease);
        assert!(!fake.following());
    }

    #[test]
    fn only_offered_profiles_are_written() {
        on_main_context(|| {
            let (service, fake) = faked();
            let write = |v: Value| service.write(None, &Value::Null, "profile", &v);
            write("power-saver".into()).expect("a write");
            write("balanced".into()).expect("a write");
            assert!(write("performance".into()).is_err(), "not offered");
            assert!(write(1i64.into()).is_err());
            assert!(service.write(None, &Value::Null, "degraded", &"x".into()).is_err());
            assert_eq!(fake.take_requests(), ["power-saver", "balanced"]);
            assert_eq!(
                *service.backed.published().values().get("profile"),
                Value::from("balanced")
            );
        });
    }

    #[test]
    fn a_write_before_the_first_snapshot_takes_any_known_profile() {
        on_main_context(|| {
            let (service, fake) = faked();
            fake.set(Snapshot::default());
            service.write(None, &Value::Null, "profile", &"performance".into()).expect("a write");
            assert!(service.write(None, &Value::Null, "profile", &"turbo".into()).is_err());
            assert_eq!(fake.take_requests(), ["performance"]);
        });
    }

    #[test]
    fn a_refused_write_starts_nothing() {
        let (service, fake) = faked();
        assert!(service.write(None, &Value::Null, "profile", &"turbo".into()).is_err());
        assert!(!service.backed.feeds().running("power") && !fake.following());
    }

    #[test]
    fn a_write_equal_to_the_profile_sends_nothing() {
        on_main_context(|| {
            let (service, fake) = faked();
            service.write(None, &Value::Null, "profile", &"balanced".into()).expect("a write");
            assert!(fake.take_requests().is_empty());
        });
    }

    #[test]
    fn staying_awake_is_written_outside_the_feed_and_only_when_it_changes() {
        let (service, fake) = faked();
        let write = |v: Value| service.write(None, &Value::Null, "stay_awake", &v);
        write(true.into()).expect("a write");
        write(true.into()).expect("a write");
        assert_eq!(*service.backed.published().values().get("stay_awake"), Value::from(true));
        write(false.into()).expect("a write");
        assert!(write("yes".into()).is_err());
        assert_eq!(fake.take_requests(), ["stay_awake on", "stay_awake off"]);
        assert!(!service.backed.feeds().running("power") && !fake.following());
    }

    #[test]
    fn the_svc_js_typedefs_name_what_it_publishes() {
        let (service, _) = faked();
        assert_typedefs_match(service.backed.published());
    }
}
