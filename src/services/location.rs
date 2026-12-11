// `svc.location` (services.md): where the machine is, from GeoClue or the time zone. One feed,
// `location`, keeps the backend locating; fields stay pending until its first answer.
use std::rc::Rc;

use super::Service;
use super::backed::Backed;
use super::feeds::Feeds;
use super::published::Published;
use super::table::{Field, Kind, Table};
use crate::engine::Value;
use crate::location::{Backend, Snapshot};

static TABLE: Table = Table {
    name: "location",
    fields: &[
        Field::new("available", Kind::Value).feed("location"),
        Field::new("latitude", Kind::Value).feed("location"),
        Field::new("longitude", Kind::Value).feed("location"),
        Field::new("accuracy", Kind::Value).feed("location"),
        Field::new("source", Kind::Value).feed("location"),
    ],
    ..Table::NONE
};

pub struct LocationService {
    backed: Rc<Backed<dyn Backend>>,
}

impl LocationService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        let backed = Backed::new(&TABLE, backend, |feeds| feeds.running("location"), values);
        Rc::new(Self { backed })
    }

    /// Swaps the backend: tests fake the location with it.
    pub fn use_backend(&self, backend: Rc<dyn Backend>) {
        self.backed.use_backend(backend);
    }
}

impl Service for LocationService {
    fn published(&self) -> &Rc<Published> {
        self.backed.published()
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(self.backed.feeds())
    }
}

fn values(s: &Snapshot) -> Vec<Value> {
    vec![
        s.is_some().into(),
        s.as_ref().map(|f| f.latitude).into(),
        s.as_ref().map(|f| f.longitude).into(),
        s.as_ref().and_then(|f| f.accuracy).into(),
        s.as_ref().map_or(Value::Null, |f| f.origin.as_str().into()),
    ]
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::location::fake::Fake;
    use crate::location::{Fix, Origin};
    use crate::testing::typedefs::assert_typedefs_match;

    fn faked() -> (Rc<LocationService>, Rc<Fake>) {
        let fake = Rc::new(Fake::default());
        let service = LocationService::new(fake.clone());
        service.backed.feeds().set_linger(std::time::Duration::ZERO);
        (service, fake)
    }

    #[test]
    fn pending_until_the_first_answer_then_a_fix_or_no_location() {
        let (service, fake) = faked();
        assert!(!service.published().is_ready());
        let berlin =
            Fix { latitude: 52.5, longitude: 13.4, accuracy: None, origin: Origin::TimeZone };
        fake.set(Some(berlin));
        let values = service.published().values();
        assert!(service.published().is_ready());
        assert_eq!(*values.get("available"), Value::from(true));
        assert_eq!(*values.get("latitude"), Value::from(52.5));
        assert_eq!(*values.get("accuracy"), Value::Null);
        assert_eq!(*values.get("source"), Value::from("time_zone"));
        fake.set(None);
        let values = service.published().values();
        assert_eq!(*values.get("available"), Value::from(false));
        assert_eq!(*values.get("longitude"), Value::Null);
        assert_eq!(*values.get("source"), Value::Null);
    }

    #[test]
    fn the_backend_follows_the_feed_and_stops_when_unread() {
        let (service, fake) = faked();
        assert!(!fake.following());
        let lease = service.backed.feeds().acquire("location");
        assert!(fake.following());
        drop(lease);
        assert!(!fake.following());
    }

    #[test]
    fn the_svc_js_typedefs_name_what_it_publishes() {
        let (service, _) = faked();
        assert_typedefs_match(service.backed.published());
    }
}
