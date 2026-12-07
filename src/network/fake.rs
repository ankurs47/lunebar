// A network backend for tests and `lunebar --test`: the test sets the snapshot and reads back what
// was followed and asked. Requests are applied to the snapshot as NetworkManager would confirm
// them; joining a secured network that isn't saved, without a password, fails as it would.
use std::cell::{Cell, RefCell};
use std::rc::Rc;

use super::{Backend, Follow, Link, Network, Outcome, Profile, Request, Snapshot};
use crate::engine::Value;

#[derive(Default)]
pub struct Fake {
    snapshot: RefCell<Snapshot>,
    follow: Cell<Follow>,
    requests: RefCell<Vec<Request>>,
    on_change: RefCell<Option<Rc<dyn Fn()>>>,
}

impl Fake {
    /// Replaces the snapshot, as if NetworkManager sent it.
    pub fn set(&self, snapshot: Snapshot) {
        *self.snapshot.borrow_mut() = snapshot;
        self.changed();
    }

    pub fn following(&self) -> Follow {
        self.follow.get()
    }

    /// The requests sent since the last call, oldest first.
    pub fn take_requests(&self) -> Vec<Request> {
        self.requests.take()
    }

    fn changed(&self) {
        let on_change = self.on_change.borrow().clone();
        if let Some(f) = on_change {
            f();
        }
    }
}

impl Backend for Fake {
    fn listen(&self, on_change: Rc<dyn Fn()>) {
        *self.on_change.borrow_mut() = Some(on_change);
    }

    fn follow(&self, follow: Follow) {
        self.follow.set(follow);
    }

    fn snapshot(&self) -> Snapshot {
        self.snapshot.borrow().clone()
    }

    fn send(&self, request: Request) -> Outcome {
        self.requests.borrow_mut().push(request.clone());
        let result = apply(&mut self.snapshot.borrow_mut(), request);
        self.changed();
        Box::pin(std::future::ready(result))
    }
}

fn apply(s: &mut Snapshot, request: Request) -> Result<(), String> {
    match request {
        Request::SetWifi(on) => s.wifi_enabled = on,
        Request::Scan => {}
        Request::Join { ssid, password } => {
            let network = s.networks.iter().find(|n| n.ssid == ssid).ok_or("out of range")?;
            if !network.known && network.security != "open" && password.is_none() {
                return Err("needs a password".into());
            }
            for n in &mut s.networks {
                n.active = n.ssid == ssid;
                n.known |= n.active;
            }
        }
        Request::Deactivate(id) => {
            s.links.retain(|l| l.id != id);
            if s.primary.as_deref() == Some(id.as_str()) {
                s.primary = None;
            }
        }
        Request::Activate(uuid) => with_profile(s, &uuid, true)?,
        Request::DeactivateProfile(uuid) => with_profile(s, &uuid, false)?,
    }
    Ok(())
}

fn with_profile(s: &mut Snapshot, uuid: &str, active: bool) -> Result<(), String> {
    let profile = s.connections.iter_mut().find(|p| p.id == uuid).ok_or("no such profile")?;
    profile.active = active;
    Ok(())
}

/// A snapshot from a test's plain object, with the service's field names: `{ available, state,
/// connectivity, primary, links, has_wifi, wifi_enabled, networks, connections, rx_rate,
/// tx_rate }`.
pub fn snapshot_of(v: &Value) -> Snapshot {
    let list = |key| match v.get(key) {
        Value::Array(items) => items.clone(),
        _ => Vec::new(),
    };
    Snapshot {
        available: v.get("available").as_bool().unwrap_or(true),
        state: known(
            v.get("state"),
            &["connected", "connecting", "disconnected", "asleep"],
            "connected",
        ),
        connectivity: known(
            v.get("connectivity"),
            &["full", "limited", "portal", "none", "unknown"],
            "full",
        ),
        primary: string(v, "primary"),
        links: list("links").iter().map(link_of).collect(),
        has_wifi: v.get("has_wifi").as_bool().unwrap_or(true),
        wifi_enabled: v.get("wifi_enabled").as_bool().unwrap_or(true),
        networks: list("networks").iter().map(network_of).collect(),
        connections: list("connections").iter().map(profile_of).collect(),
        rx_rate: v.get("rx_rate").as_f64().unwrap_or(f64::NAN),
        tx_rate: v.get("tx_rate").as_f64().unwrap_or(f64::NAN),
    }
}

const KINDS: &[&str] = &["wifi", "ethernet", "vpn", "other"];

fn link_of(v: &Value) -> Link {
    let strings = |key| match v.get(key) {
        Value::Array(items) => items.iter().filter_map(Value::as_str).map(str::to_owned).collect(),
        _ => Vec::new(),
    };
    Link {
        id: string(v, "id").unwrap_or_default(),
        kind: known(v.get("kind"), KINDS, "other"),
        name: string(v, "name").unwrap_or_default(),
        device: string(v, "device"),
        strength: v.get("strength").as_f64().unwrap_or(f64::NAN),
        addresses: strings("addresses"),
        gateway: string(v, "gateway"),
        dns: strings("dns"),
        hw_address: string(v, "hw_address"),
    }
}

fn network_of(v: &Value) -> Network {
    Network {
        ssid: string(v, "ssid").unwrap_or_default(),
        strength: v.get("strength").as_f64().unwrap_or(f64::NAN),
        security: known(v.get("security"), &["open", "wep", "wpa2", "wpa3", "enterprise"], "open"),
        band: (!v.get("band").is_null()).then(|| known(v.get("band"), &["2.4", "5", "6"], "5")),
        active: v.get("active").as_bool().unwrap_or(false),
        known: v.get("known").as_bool().unwrap_or(false),
    }
}

fn profile_of(v: &Value) -> Profile {
    Profile {
        id: string(v, "id").unwrap_or_default(),
        name: string(v, "name").unwrap_or_default(),
        kind: known(v.get("kind"), KINDS, "other"),
        active: v.get("active").as_bool().unwrap_or(false),
    }
}

fn string(v: &Value, key: &str) -> Option<String> {
    v.get(key).as_str().map(str::to_owned)
}

// The static name `given` matches, else `default`.
fn known(given: &Value, names: &[&'static str], default: &'static str) -> &'static str {
    given.as_str().and_then(|g| names.iter().find(|n| **n == g)).copied().unwrap_or(default)
}
