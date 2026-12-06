// `svc.battery` (services.md): the laptop's battery from UPower's display device, and every device
// with a battery as a list. One feed, `battery`, keeps the backend following UPower; `available`
// needs the display device's properties, so it belongs to the feed too.
use std::cell::RefCell;
use std::rc::Rc;

use super::Service;
use super::feeds::Feeds;
use super::published::Published;
use super::table::{Field, Kind, Table};
use crate::battery::{Backend, Device, Snapshot};
use crate::engine::{HostError, Value};

static TABLE: Table = Table {
    fields: &[
        Field::new("available", Kind::Value).feed("battery"),
        Field::new("percent", Kind::Value).feed("battery"),
        Field::new("state", Kind::Value).feed("battery"),
        Field::new("on_battery", Kind::Value).feed("battery"),
        Field::new("time_to_empty", Kind::Value).feed("battery"),
        Field::new("time_to_full", Kind::Value).feed("battery"),
        Field::new("rate", Kind::Value).feed("battery"),
        Field::new("devices", Kind::List).feed("battery"),
    ],
    methods: &[],
    item_methods: &[],
    item_writes: &[],
    async_methods: &[],
    async_item_methods: &[],
};

pub struct BatteryService {
    backend: RefCell<Rc<dyn Backend>>,
    published: Rc<Published>,
    feeds: Rc<Feeds>,
}

impl BatteryService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        let service = Rc::new(Self {
            published: Published::new(&TABLE, values(&Snapshot::default())),
            feeds: Feeds::new(TABLE.feeds()),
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

    /// Swaps the backend: tests fake UPower with it.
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
        self.backend().follow(self.feeds.running("battery"));
    }

    fn republish(&self) {
        self.published.publish(values(&self.backend().snapshot()));
    }
}

impl Service for BatteryService {
    fn published(&self) -> &Rc<Published> {
        &self.published
    }

    fn call(&self, method: &str, _: &[Value]) -> Result<Value, HostError> {
        Err(HostError::invalid(format!("battery: no method '{method}'")))
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(&self.feeds)
    }
}

// The fields' values in the table's order. Without a laptop battery the display device's fields
// are neutral; the devices are listed whenever UPower runs.
fn values(s: &Snapshot) -> Vec<Value> {
    let laptop = s.display.as_ref().filter(|d| d.kind == "battery" && d.present);
    let number = |f: fn(&Device) -> f64| laptop.map_or(f64::NAN, f).into();
    vec![
        laptop.is_some().into(),
        number(|d| d.percent),
        laptop.map_or(Value::Null, |d| d.state.into()),
        (laptop.is_some() && s.on_battery).into(),
        number(|d| d.time_to_empty),
        number(|d| d.time_to_full),
        number(|d| d.rate),
        Value::Array(listed(&s.devices).into_iter().map(device).collect()),
    ]
}

// Present devices other than the AC adapter: laptop batteries first, then by kind and name.
fn listed(devices: &[Device]) -> Vec<&Device> {
    let mut list: Vec<&Device> =
        devices.iter().filter(|d| d.present && d.kind != "line_power").collect();
    list.sort_by(|a, b| {
        (a.kind != "battery", a.kind, &a.name, &a.id).cmp(&(
            b.kind != "battery",
            b.kind,
            &b.name,
            &b.id,
        ))
    });
    list
}

fn device(d: &Device) -> Value {
    let optional = |s: &Option<String>| s.as_deref().map_or(Value::Null, Value::from);
    Value::object([
        ("id", d.id.as_str().into()),
        ("name", optional(&d.name)),
        ("kind", d.kind.into()),
        ("percent", d.percent.into()),
        ("state", d.state.into()),
        ("icon", optional(&d.icon)),
    ])
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::battery::fake::Fake;

    fn dev(id: &str, kind: &'static str, name: &str) -> Device {
        Device {
            id: id.into(),
            kind,
            present: true,
            name: Some(name.into()),
            percent: 50.0,
            ..Device::default()
        }
    }

    fn snapshot() -> Snapshot {
        let display = Device {
            state: "discharging",
            time_to_empty: 3600.0,
            rate: 8.0,
            ..dev("/display", "battery", "")
        };
        Snapshot {
            on_battery: true,
            display: Some(display),
            devices: vec![
                dev("/ac", "line_power", "AC"),
                dev("/mouse", "mouse", "MX"),
                Device { present: false, ..dev("/bat1", "battery", "Slot") },
                dev("/bat0", "battery", "Laptop"),
                dev("/kbd", "keyboard", "K"),
            ],
        }
    }

    fn faked() -> (Rc<BatteryService>, Rc<Fake>) {
        let fake = Rc::new(Fake::default());
        fake.set(snapshot());
        let service = BatteryService::new(fake.clone());
        service.feeds.set_linger(std::time::Duration::ZERO);
        (service, fake)
    }

    fn ids(values: &Value) -> Vec<String> {
        let Value::Array(devices) = values.get("devices") else { panic!("devices") };
        devices.iter().filter_map(|d| d.get("id").as_str().map(str::to_owned)).collect()
    }

    #[test]
    fn the_display_device_is_the_battery_and_devices_are_ordered_by_kind() {
        let (service, _) = faked();
        let values = service.published.values();
        assert_eq!(*values.get("available"), Value::from(true));
        assert_eq!(*values.get("state"), Value::from("discharging"));
        assert_eq!(*values.get("on_battery"), Value::from(true));
        assert_eq!(*values.get("time_to_empty"), Value::from(3600.0));
        assert_eq!(ids(&values), ["/bat0", "/kbd", "/mouse"]);
    }

    #[test]
    fn without_a_laptop_battery_its_fields_are_neutral_but_devices_stay() {
        let (service, fake) = faked();
        let ups = Device { kind: "ups", ..snapshot().display.expect("a display") };
        fake.set(Snapshot { display: Some(ups), ..snapshot() });
        let values = service.published.values();
        assert_eq!(*values.get("available"), Value::from(false));
        assert_eq!(*values.get("state"), Value::Null);
        assert_eq!(*values.get("on_battery"), Value::from(false));
        assert!(values.get("percent").as_f64().is_some_and(f64::is_nan));
        assert_eq!(ids(&values).len(), 3);
        fake.set(Snapshot::default());
        assert!(ids(&service.published.values()).is_empty(), "UPower gone");
    }

    #[test]
    fn the_backend_follows_the_feed() {
        let (service, fake) = faked();
        assert!(!fake.following());
        let lease = service.feeds.acquire("battery");
        assert!(fake.following());
        drop(lease);
        assert!(!fake.following());
    }
}
