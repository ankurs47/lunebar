// `svc.bluetooth` (services.md): BlueZ's adapter and devices in one `devices` feed, and the
// `discovery` hold, which scans while JS holds it. Power and a device's trust are writable fields;
// connecting, disconnecting, pairing and forgetting are async methods on the devices, whose
// Promise settles when BlueZ answers.
use std::rc::{Rc, Weak};

use super::backed::Backed;
use super::feeds::Feeds;
use super::published::Published;
use super::setter::{Done, Setter};
use super::table::{Field, ItemField, ItemMethod, Kind, Table};
use super::{AsyncResult, Service, failed, id_arg};
use crate::bluetooth::{Backend, Device, Follow, Request, Snapshot};
use crate::engine::{HostError, Value};

const DEVICES: &str = "devices";

static TABLE: Table = Table {
    name: "bluetooth",
    fields: &[
        Field::new("available", Kind::Value).feed(DEVICES),
        Field::new("powered", Kind::Value).feed(DEVICES).writable(),
        Field::new("discovering", Kind::Value).feed(DEVICES),
        Field::new("devices", Kind::List).feed(DEVICES),
    ],
    item_writes: &[ItemField { list: DEVICES, name: "trusted" }],
    async_item_methods: &[
        ItemMethod { list: DEVICES, name: "connect_device", method: "connect_device" },
        ItemMethod { list: DEVICES, name: "disconnect_device", method: "disconnect_device" },
        ItemMethod { list: DEVICES, name: "pair", method: "pair_device" },
        ItemMethod { list: DEVICES, name: "forget", method: "forget_device" },
    ],
    holds: &["discovery"],
    ..Table::NONE
};

/// What a write goes to.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
enum Target {
    Powered,
    /// A device's trust, by address.
    Trusted(String),
}

pub struct BluetoothService {
    backed: Rc<Backed<dyn Backend>>,
    setter: Rc<Setter<Target>>,
}

impl BluetoothService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        Rc::new_cyclic(|weak: &Weak<Self>| Self {
            backed: Backed::new(&TABLE, backend, follow, values),
            setter: Setter::new(sender(weak.clone())),
        })
    }

    /// Swaps the backend: tests fake BlueZ with it.
    pub fn use_backend(&self, backend: Rc<dyn Backend>) {
        self.backed.use_backend(backend);
    }

    fn request(method: &str, args: &[Value]) -> Result<Request, HostError> {
        let id = id_arg("bluetooth", method, args, 0)?.to_owned();
        Ok(match method {
            "connect_device" => Request::Connect(id),
            "disconnect_device" => Request::Disconnect(id),
            "pair_device" => Request::Pair(id),
            "forget_device" => Request::Forget(id),
            _ => return Err(HostError::invalid(format!("bluetooth: no method '{method}'"))),
        })
    }

    // The write's target and the value confirmed now.
    fn target(
        &self,
        list: Option<&str>,
        id: &Value,
        field: &str,
    ) -> Result<(Target, bool), HostError> {
        let snapshot = self.backed.backend().snapshot();
        match (list, field) {
            (None, "powered") => Ok((Target::Powered, snapshot.powered)),
            (Some(DEVICES), "trusted") => {
                let id = id.as_str().unwrap_or_default();
                let device = snapshot.devices.iter().find(|d| d.id == id);
                let device = device
                    .ok_or_else(|| HostError::invalid(format!("bluetooth: no device {id}")))?;
                Ok((Target::Trusted(device.id.clone()), device.trusted))
            }
            _ => Err(HostError::invalid(format!("bluetooth: {field} isn't writable"))),
        }
    }
}

impl Service for BluetoothService {
    fn published(&self) -> &Rc<Published> {
        self.backed.published()
    }

    fn call_async(&self, method: &str, args: &[Value]) -> AsyncResult {
        let request = match Self::request(method, args) {
            Ok(r) => r,
            Err(e) => return failed(e),
        };
        // Held for the call's whole life (a pairing waits up to a minute), then the feed lingers.
        let lease = self.backed.feeds().acquire(DEVICES);
        let outcome = self.backed.backend().send(request);
        let action = action(method);
        Box::pin(async move {
            let result = outcome.await;
            drop(lease);
            result
                .map(|()| Value::Null)
                .map_err(|e| crate::services::action_failed("bluetooth", action, e))
        })
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(self.backed.feeds())
    }

    fn write(
        &self,
        list: Option<&str>,
        id: &Value,
        field: &str,
        value: &Value,
    ) -> Result<(), HostError> {
        let (target, current) = self.target(list, id, field)?;
        let on = value
            .as_bool()
            .ok_or_else(|| HostError::invalid(format!("bluetooth: {field}: true or false")))?;
        self.backed.feeds().touch(DEVICES);
        self.setter.write(target, on.into(), &current.into());
        Ok(())
    }
}

fn follow(feeds: &Feeds) -> Follow {
    Follow { devices: feeds.running(DEVICES), discovery: feeds.running("discovery") }
}

// What an error names the method as: `connect` rather than `connect_device`.
fn action(method: &str) -> &'static str {
    match method {
        "connect_device" => "connect",
        "disconnect_device" => "disconnect",
        "pair_device" => "pair",
        _ => "forget",
    }
}

// The setter's sender: power or trust, through the current backend.
fn sender(weak: Weak<BluetoothService>) -> impl Fn(&Target, &Value, Done) {
    move |target, value, done| {
        let Some(service) = weak.upgrade() else { return done() };
        let on = value.as_bool().unwrap_or(true);
        let request = match target {
            Target::Powered => Request::SetPowered(on),
            Target::Trusted(id) => Request::SetTrusted(id.clone(), on),
        };
        let outcome = service.backed.backend().send(request);
        gtk::glib::spawn_future_local(async move {
            if let Err(e) = outcome.await {
                log::warn!(target: "bluetooth", "can't switch it: {e}");
            }
            done();
        });
    }
}

// The fields' values in the table's order.
fn values(s: &Snapshot) -> Vec<Value> {
    vec![
        s.available.into(),
        s.powered.into(),
        s.discovering.into(),
        Value::Array(s.devices.iter().map(device).collect()),
    ]
}

fn device(d: &Device) -> Value {
    Value::object([
        ("id", d.id.as_str().into()),
        ("name", d.name.as_str().into()),
        ("icon", d.icon.as_deref().into()),
        ("paired", d.paired.into()),
        ("trusted", d.trusted.into()),
        ("connected", d.connected.into()),
        ("busy", d.busy.into()),
        ("battery", d.battery.into()),
    ])
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::bluetooth::fake::Fake;
    use crate::testing::typedefs::assert_typedefs_match;
    use crate::testing::{on_main_context, settled};

    const PODS: &str = "00:11:22:33:44:55";

    fn snapshot() -> Snapshot {
        let pods = Device {
            id: PODS.into(),
            name: "Pods".into(),
            icon: Some("audio-headset".into()),
            paired: true,
            battery: Some(80.0),
            ..Device::default()
        };
        Snapshot { available: true, powered: true, discovering: false, devices: vec![pods] }
    }

    fn faked() -> (Rc<BluetoothService>, Rc<Fake>) {
        let fake = Rc::new(Fake::default());
        let service = BluetoothService::new(fake.clone());
        service.backed.feeds().set_linger(std::time::Duration::ZERO);
        fake.set(snapshot());
        (service, fake)
    }

    #[test]
    fn the_hold_follows_discovery_and_the_feed_the_devices() {
        let (service, fake) = faked();
        assert_eq!(fake.following(), Follow::default());
        let devices = service.backed.feeds().acquire(DEVICES);
        assert_eq!(fake.following(), Follow { devices: true, discovery: false });
        let hold = service.backed.feeds().acquire("discovery");
        assert_eq!(fake.following(), Follow { devices: true, discovery: true });
        drop((devices, hold));
        assert_eq!(fake.following(), Follow::default());
    }

    #[test]
    fn methods_ask_by_address_and_reject_with_the_reason() {
        on_main_context(|| {
            let (service, fake) = faked();
            let ok = settled(service.call_async("connect_device", &[PODS.into()]));
            assert_eq!(ok, Ok(Value::Null));
            fake.update(|s| s.powered = false);
            let error =
                settled(service.call_async("pair_device", &[PODS.into()])).expect_err("off");
            assert_eq!(error.message, "bluetooth: pair: Not Ready");
            let gone = settled(service.call_async("forget_device", &["nope".into()]))
                .expect_err("unknown");
            assert_eq!(gone.message, "bluetooth: forget: no such device");
            assert_eq!(
                fake.take_requests(),
                [
                    Request::Connect(PODS.into()),
                    Request::Pair(PODS.into()),
                    Request::Forget("nope".into())
                ]
            );
            assert!(settled(service.call_async("connect_device", &[])).is_err());
        });
    }

    #[test]
    fn power_and_trust_are_written_through_the_setter() {
        on_main_context(|| {
            let (service, fake) = faked();
            service.write(None, &Value::Null, "powered", &false.into()).expect("a write");
            let pods = Value::from(PODS);
            service.write(Some(DEVICES), &pods, "trusted", &true.into()).expect("a write");
            // Already trusted, as the fake confirmed it: nothing sent.
            gtk::glib::MainContext::default().iteration(false);
            service.write(Some(DEVICES), &pods, "trusted", &true.into()).expect("a write");
            let sent = [Request::SetPowered(false), Request::SetTrusted(PODS.into(), true)];
            assert_eq!(fake.take_requests(), sent);
            assert!(service.write(None, &Value::Null, "powered", &"on".into()).is_err());
            assert!(service.write(None, &Value::Null, "discovering", &true.into()).is_err());
            assert!(service.write(Some(DEVICES), &"x".into(), "trusted", &true.into()).is_err());
        });
    }

    #[test]
    fn the_svc_js_typedefs_name_what_it_publishes() {
        let (service, _) = faked();
        assert_typedefs_match(service.backed.published());
    }
}
