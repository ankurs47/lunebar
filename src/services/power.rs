// `svc.power` (services.md): logind's presence as `available`, from a name watch that starts with
// the service, and power-profiles-daemon's profile in the `power` feed, written through a
// coalescing setter.
use std::cell::RefCell;
use std::rc::{Rc, Weak};

use super::Service;
use super::feeds::Feeds;
use super::published::Published;
use super::setter::{Done, Setter};
use super::table::{Field, Kind, Table};
use crate::engine::{HostError, Value};
use crate::power::{Backend, Snapshot};

static TABLE: Table = Table {
    fields: &[
        Field::new("available", Kind::Value),
        Field::new("profile", Kind::Value).feed("power").writable(),
        Field::new("profiles", Kind::Value).feed("power"),
        Field::new("degraded", Kind::Value).feed("power"),
    ],
    methods: &[],
    item_methods: &[],
    item_writes: &[],
    async_methods: &[],
    async_item_methods: &[],
};

const KNOWN_PROFILES: [&str; 3] = ["power-saver", "balanced", "performance"];

pub struct PowerService {
    backend: RefCell<Rc<dyn Backend>>,
    published: Rc<Published>,
    feeds: Rc<Feeds>,
    setter: Rc<Setter<()>>,
}

impl PowerService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        let service = Rc::new_cyclic(|weak: &Weak<Self>| Self {
            published: Published::new(&TABLE, values(&Snapshot::default())),
            feeds: Feeds::new(TABLE.feeds()),
            setter: Setter::new(sender(weak.clone())),
            backend: RefCell::new(backend.clone()),
        });
        let weak = Rc::downgrade(&service);
        service.feeds.listen(move |_, _| {
            if let Some(s) = weak.upgrade() {
                s.follow();
            }
        });
        service.use_backend(backend);
        service
    }

    /// Swaps the backend: tests fake the daemons with it.
    pub fn use_backend(self: &Rc<Self>, backend: Rc<dyn Backend>) {
        let weak = Rc::downgrade(self);
        backend.listen(Rc::new(move || {
            if let Some(s) = weak.upgrade() {
                s.republish();
            }
        }));
        let old = self.backend.replace(backend);
        old.follow(false);
        self.follow();
        self.republish();
    }

    fn backend(&self) -> Rc<dyn Backend> {
        self.backend.borrow().clone()
    }

    fn follow(&self) {
        self.backend().follow(self.feeds.running("power"));
    }

    fn republish(&self) {
        self.published.publish(values(&self.backend().snapshot()));
    }
}

impl Service for PowerService {
    fn published(&self) -> &Rc<Published> {
        &self.published
    }

    fn call(&self, method: &str, _: &[Value]) -> Result<Value, HostError> {
        Err(HostError::invalid(format!("power: no method '{method}'")))
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(&self.feeds)
    }

    fn write(
        &self,
        list: Option<&str>,
        _: &Value,
        field: &str,
        value: &Value,
    ) -> Result<(), HostError> {
        if list.is_some() || field != "profile" {
            return Err(HostError::invalid(format!("power: {field} isn't writable")));
        }
        let snapshot = self.backend().snapshot();
        // Before the first snapshot (a write that starts the feed), any profile the daemon knows.
        let offered: Vec<&str> = match snapshot.profiles.is_empty() {
            true => KNOWN_PROFILES.to_vec(),
            false => snapshot.profiles.iter().map(String::as_str).collect(),
        };
        let Some(profile) = value.as_str().filter(|p| offered.contains(p)) else {
            let offered = offered.join(", ");
            return Err(HostError::invalid(format!("power: profile: one of [{offered}]")));
        };
        self.feeds.touch("power");
        let current = snapshot.profile.as_deref().map_or(Value::Null, Value::from);
        self.setter.write((), profile.into(), &current);
        Ok(())
    }
}

// The setter's sender: each coalesced write asks the current backend for the profile.
fn sender(weak: Weak<PowerService>) -> impl Fn(&(), &Value, Done) {
    move |_, value, done| {
        let Some(service) = weak.upgrade() else { return done() };
        service.backend().set_profile(value.as_str().unwrap_or(""), Box::new(move |_| done()));
    }
}

// The fields' values in the table's order.
fn values(s: &Snapshot) -> Vec<Value> {
    let optional = |v: &Option<String>| v.as_deref().map_or(Value::Null, Value::from);
    vec![
        s.logind.into(),
        optional(&s.profile),
        Value::Array(s.profiles.iter().map(|p| p.as_str().into()).collect()),
        optional(&s.degraded),
    ]
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::power::fake::Fake;
    use crate::testing::on_main_context;

    fn faked() -> (Rc<PowerService>, Rc<Fake>) {
        let fake = Rc::new(Fake::default());
        fake.set(Snapshot {
            logind: true,
            profile: Some("balanced".into()),
            profiles: vec!["power-saver".into(), "balanced".into()],
            degraded: None,
        });
        let service = PowerService::new(fake.clone());
        service.feeds.set_linger(std::time::Duration::ZERO);
        (service, fake)
    }

    #[test]
    fn the_profile_and_logind_are_published_and_the_backend_follows_the_feed() {
        let (service, fake) = faked();
        let values = service.published.values();
        assert_eq!(*values.get("available"), Value::from(true));
        assert_eq!(*values.get("profile"), Value::from("balanced"));
        assert!(!fake.following());
        let lease = service.feeds.acquire("power");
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
            assert_eq!(*service.published.values().get("profile"), Value::from("balanced"));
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
        assert!(!service.feeds.running("power") && !fake.following());
    }

    #[test]
    fn a_write_equal_to_the_profile_sends_nothing() {
        on_main_context(|| {
            let (service, fake) = faked();
            service.write(None, &Value::Null, "profile", &"balanced".into()).expect("a write");
            assert!(fake.take_requests().is_empty());
        });
    }
}
