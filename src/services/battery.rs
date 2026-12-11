// `svc.battery` (services.md): the laptop's battery from UPower's display device, and every device
// with a battery as a list. One feed, `battery`, keeps the backend following UPower; `available`
// needs the display device's properties, so it belongs to the feed too.
use std::rc::Rc;

use super::Service;
use super::backed::Backed;
use super::feeds::Feeds;
use super::published::Published;
use super::table::{Field, Kind, Table};
use crate::battery::{Backend, Device, Snapshot};
use crate::engine::Value;

static TABLE: Table = Table {
    name: "battery",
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
    ..Table::NONE
};

pub struct BatteryService {
    backed: Rc<Backed<dyn Backend>>,
}

impl BatteryService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        let backed = Backed::new(&TABLE, backend, |feeds| feeds.running("battery"), values);
        Rc::new(Self { backed })
    }

    /// Swaps the backend: tests fake UPower with it.
    pub fn use_backend(&self, backend: Rc<dyn Backend>) {
        self.backed.use_backend(backend);
    }
}

impl Service for BatteryService {
    fn published(&self) -> &Rc<Published> {
        self.backed.published()
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(self.backed.feeds())
    }
}

// The fields' values in the table's order. Without a laptop battery the display device's fields
// are neutral; the devices are listed whenever UPower runs.
fn values(s: &Snapshot) -> Vec<Value> {
    let laptop = s.display.as_ref().filter(|d| d.kind == "battery" && d.present);
    let number = |f: fn(&Device) -> Option<f64>| laptop.and_then(f).into();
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
    Value::object([
        ("id", d.id.as_str().into()),
        ("name", d.name.as_deref().into()),
        ("kind", d.kind.into()),
        ("percent", d.percent.into()),
        ("state", d.state.into()),
        ("icon", d.icon.as_deref().into()),
    ])
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::battery::fake::Fake;
    use crate::testing::typedefs::assert_typedefs_match;

    fn dev(id: &str, kind: &'static str, name: &str) -> Device {
        Device {
            id: id.into(),
            kind,
            present: true,
            name: Some(name.into()),
            percent: Some(50.0),
            ..Device::default()
        }
    }

    fn snapshot() -> Snapshot {
        let display = Device {
            state: "discharging",
            time_to_empty: Some(3600.0),
            rate: Some(8.0),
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
        let service = BatteryService::new(fake.clone());
        service.backed.feeds().set_linger(std::time::Duration::ZERO);
        fake.set(snapshot());
        (service, fake)
    }

    fn ids(values: &Value) -> Vec<String> {
        let Value::Array(devices) = values.get("devices") else { panic!("devices") };
        devices.iter().filter_map(|d| d.get("id").as_str().map(str::to_owned)).collect()
    }

    #[test]
    fn the_display_device_is_the_battery_and_devices_are_ordered_by_kind() {
        let (service, _) = faked();
        let values = service.backed.published().values();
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
        let values = service.backed.published().values();
        assert_eq!(*values.get("available"), Value::from(false));
        assert_eq!(*values.get("state"), Value::Null);
        assert_eq!(*values.get("on_battery"), Value::from(false));
        assert_eq!(*values.get("percent"), Value::Null);
        assert_eq!(ids(&values).len(), 3);
        fake.set(Snapshot::default());
        assert!(ids(&service.backed.published().values()).is_empty(), "UPower gone");
    }

    #[test]
    fn an_unknown_method_names_the_service() {
        let (service, _) = faked();
        let e = service.call("charge", &[]).expect_err("no such method");
        assert_eq!(e.message, "battery: no method 'charge'");
    }

    #[test]
    fn the_backend_follows_the_feed() {
        let (service, fake) = faked();
        assert!(!fake.following());
        let lease = service.backed.feeds().acquire("battery");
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
