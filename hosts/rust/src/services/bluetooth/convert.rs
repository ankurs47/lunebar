// BlueZ's objects as a snapshot: the first adapter by path, and its devices. A device found by a
// scan with no name of its own (its alias is then its address) is left out: nothing tells it apart.
use std::collections::BTreeSet;

use gtk::glib;

use super::{Device, Snapshot};
use crate::platform::dbus::Props;

pub const ADAPTER: &str = "org.bluez.Adapter1";
pub const DEVICE: &str = "org.bluez.Device1";
pub const BATTERY: &str = "org.bluez.Battery1";

/// One object's properties, for each of the interfaces read.
#[derive(Debug, Default)]
pub struct Object {
    pub path: String,
    pub adapter: Option<Props>,
    pub device: Option<Props>,
    pub battery: Option<Props>,
}

/// The adapter used: the first by path (`hci0`).
pub fn adapter(objects: &[Object]) -> Option<&Object> {
    objects.iter().filter(|o| o.adapter.is_some()).min_by(|a, b| a.path.cmp(&b.path))
}

/// The snapshot `objects` make, with `busy` the addresses Lunebar is acting on.
pub fn snapshot(objects: &[Object], busy: &BTreeSet<String>) -> Snapshot {
    let Some(adapter) = adapter(objects) else { return Snapshot::default() };
    let props = adapter.adapter.as_ref();
    let flag = |name| props.and_then(|p| value::<bool>(p, name)).unwrap_or(false);
    let mut devices: Vec<Device> = objects
        .iter()
        .filter(|o| of_adapter(o, &adapter.path))
        .filter_map(|o| device(o, busy))
        .collect();
    devices.sort_by(|a, b| order(a).cmp(&order(b)));
    Snapshot {
        available: true,
        powered: flag("Powered"),
        discovering: flag("Discovering"),
        devices,
    }
}

/// The object path of the device at `address` on the adapter.
pub fn device_path(objects: &[Object], address: &str) -> Option<String> {
    let adapter = adapter(objects)?;
    let at = |o: &&Object| {
        let props = o.device.as_ref();
        of_adapter(o, &adapter.path)
            && props.and_then(|p| value::<String>(p, "Address")).as_deref() == Some(address)
    };
    objects.iter().find(at).map(|o| o.path.clone())
}

fn of_adapter(o: &Object, adapter: &str) -> bool {
    let path = o.device.as_ref().and_then(|p| p.get("Adapter")).and_then(object_path);
    path.as_deref() == Some(adapter)
}

fn device(o: &Object, busy: &BTreeSet<String>) -> Option<Device> {
    let p = o.device.as_ref()?;
    let id: String = value(p, "Address")?;
    let flag = |name| value::<bool>(p, name).unwrap_or(false);
    let (paired, connected) = (flag("Paired"), flag("Connected"));
    if !(text(p, "Name").is_some() || paired || connected) {
        return None;
    }
    let battery = o.battery.as_ref().and_then(|b| value::<u8>(b, "Percentage"));
    Some(Device {
        name: text(p, "Alias").unwrap_or_else(|| id.clone()),
        icon: text(p, "Icon"),
        paired,
        trusted: flag("Trusted"),
        connected,
        busy: busy.contains(&id),
        battery: battery.map(f64::from),
        id,
    })
}

// Connected first, then paired, then by name.
fn order(d: &Device) -> (bool, bool, String, &str) {
    (!d.connected, !d.paired, d.name.to_lowercase(), &d.id)
}

fn value<T: glib::variant::FromVariant>(props: &Props, name: &str) -> Option<T> {
    props.get(name)?.get()
}

// A string property, unless empty.
fn text(props: &Props, name: &str) -> Option<String> {
    value::<String>(props, name).filter(|s| !s.is_empty())
}

fn object_path(v: &glib::Variant) -> Option<String> {
    v.get::<glib::variant::ObjectPath>().map(|p| p.as_str().to_owned())
}

#[cfg(test)]
mod tests {
    use glib::variant::{ObjectPath, ToVariant};

    use super::*;

    const HCI0: &str = "/org/bluez/hci0";

    fn adapter_at(path: &str, powered: bool) -> Object {
        let props = Props::from([
            ("Powered".to_owned(), powered.to_variant()),
            ("Discovering".to_owned(), false.to_variant()),
        ]);
        Object { path: path.into(), adapter: Some(props), ..Object::default() }
    }

    fn device_at(adapter: &str, address: &str, extra: &[(&str, glib::Variant)]) -> Object {
        let mut props = Props::from([
            ("Address".to_owned(), address.to_variant()),
            ("Adapter".to_owned(), ObjectPath::try_from(adapter).expect("a path").to_variant()),
        ]);
        props.extend(extra.iter().map(|(k, v)| ((*k).to_owned(), v.clone())));
        let path = format!("{adapter}/dev_{}", address.replace(':', "_"));
        Object { path, device: Some(props), ..Object::default() }
    }

    #[test]
    fn no_adapter_is_unavailable() {
        assert_eq!(snapshot(&[], &BTreeSet::new()), Snapshot::default());
    }

    #[test]
    fn the_first_adapter_is_used_with_its_own_devices() {
        let named = [("Name", "Pods".to_variant()), ("Alias", "Pods".to_variant())];
        let objects = [
            adapter_at("/org/bluez/hci1", false),
            adapter_at(HCI0, true),
            device_at("/org/bluez/hci1", "00:00:00:00:00:01", &named),
            device_at(HCI0, "00:00:00:00:00:02", &named),
        ];
        let s = snapshot(&objects, &BTreeSet::new());
        assert!(s.available && s.powered);
        let ids: Vec<_> = s.devices.iter().map(|d| d.id.as_str()).collect();
        assert_eq!(ids, ["00:00:00:00:00:02"]);
        assert_eq!(
            device_path(&objects, "00:00:00:00:00:02").as_deref(),
            Some("/org/bluez/hci0/dev_00_00_00_00_00_02")
        );
        assert_eq!(device_path(&objects, "00:00:00:00:00:01"), None);
    }

    #[test]
    fn unnamed_scan_results_are_left_out_and_the_rest_ordered() {
        let alias = |a: &str| ("Alias", a.to_variant());
        let mut mouse =
            device_at(HCI0, "00:00:00:00:00:03", &[alias("mouse"), ("Paired", true.to_variant())]);
        mouse.battery = Some(Props::from([("Percentage".to_owned(), 40u8.to_variant())]));
        let objects = [
            adapter_at(HCI0, true),
            device_at(HCI0, "00:00:00:00:00:01", &[alias("00-00-00-00-00-01")]),
            device_at(HCI0, "00:00:00:00:00:06", &[alias(""), ("Name", "".to_variant())]),
            device_at(HCI0, "00:00:00:00:00:02", &[alias("Zed"), ("Name", "Zed".to_variant())]),
            device_at(HCI0, "00:00:00:00:00:04", &[alias("Apple"), ("Name", "Apple".to_variant())]),
            mouse,
            device_at(
                HCI0,
                "00:00:00:00:00:05",
                &[alias("Pods"), ("Connected", true.to_variant()), ("Paired", true.to_variant())],
            ),
        ];
        let busy = BTreeSet::from(["00:00:00:00:00:05".to_owned()]);
        let s = snapshot(&objects, &busy);
        let names: Vec<_> = s.devices.iter().map(|d| d.name.as_str()).collect();
        assert_eq!(names, ["Pods", "mouse", "Apple", "Zed"]);
        assert!(s.devices[0].busy && !s.devices[1].busy);
        assert_eq!(s.devices[1].battery, Some(40.0));
    }
}
