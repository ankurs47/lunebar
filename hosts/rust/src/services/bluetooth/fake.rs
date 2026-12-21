// A Bluetooth backend for tests and `lunebar --test`: the test sets the snapshot and reads back what
// was followed and asked. Requests are applied to the snapshot as BlueZ would confirm them; acting
// on a device while the adapter is off fails as it would.
use super::{Backend, Device, Follow, Request, Snapshot};
use crate::services::core::source::{FakeSource, Write};
use crate::value::Value;

pub type Fake = FakeSource<Snapshot, Follow, Request>;

impl Backend for Fake {
    fn send(&self, request: Request) -> Write {
        self.record(request.clone());
        let result = self.update(|s| apply(s, request));
        Box::pin(std::future::ready(result))
    }
}

fn apply(s: &mut Snapshot, request: Request) -> Result<(), String> {
    if !s.available {
        return Err("no Bluetooth adapter".into());
    }
    match request {
        Request::SetPowered(on) => {
            s.powered = on;
            s.discovering &= on;
        }
        Request::SetTrusted(id, on) => device(s, &id)?.trusted = on,
        Request::Connect(id) => powered_device(s, &id)?.connected = true,
        Request::Disconnect(id) => device(s, &id)?.connected = false,
        Request::Pair(id) => {
            let d = powered_device(s, &id)?;
            d.paired = true;
            d.trusted = true;
        }
        Request::Forget(id) => {
            device(s, &id)?;
            s.devices.retain(|d| d.id != id);
        }
    }
    Ok(())
}

fn device<'a>(s: &'a mut Snapshot, id: &str) -> Result<&'a mut Device, String> {
    s.devices.iter_mut().find(|d| d.id == id).ok_or_else(|| "no such device".into())
}

fn powered_device<'a>(s: &'a mut Snapshot, id: &str) -> Result<&'a mut Device, String> {
    if !s.powered {
        return Err("Not Ready".into());
    }
    device(s, id)
}

/// A snapshot from a test's plain object, with the service's field names: `{ available, powered,
/// discovering, devices }`, devices as published (`id`, `name`, `icon`, `paired`, ...).
pub fn snapshot_of(v: &Value) -> Snapshot {
    let flag = |v: &Value, key, default| v.get(key).as_bool().unwrap_or(default);
    Snapshot {
        available: flag(v, "available", true),
        powered: flag(v, "powered", true),
        discovering: flag(v, "discovering", false),
        devices: v
            .get("devices")
            .items()
            .iter()
            .map(|d| Device {
                id: d.string("id").unwrap_or_default(),
                name: d.string("name").unwrap_or_default(),
                icon: d.string("icon"),
                paired: flag(d, "paired", false),
                trusted: flag(d, "trusted", false),
                connected: flag(d, "connected", false),
                busy: flag(d, "busy", false),
                battery: d.get("battery").as_f64(),
            })
            .collect(),
    }
}
