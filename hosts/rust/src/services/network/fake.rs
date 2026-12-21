// A network backend for tests and `lunebar --test`: the test sets the snapshot and reads back what
// was followed and asked. Requests are applied to the snapshot as NetworkManager would confirm
// them; joining a secured network that isn't saved, without a password, fails as it would.
use super::{Backend, Follow, Link, Network, Outcome, Profile, Request, Snapshot};
use crate::services::core::source::FakeSource;
use crate::value::Value;

pub type Fake = FakeSource<Snapshot, Follow, Request>;

impl Backend for Fake {
    fn send(&self, request: Request) -> Outcome {
        self.record(request.clone());
        let result = self.update(|s| apply(s, request));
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
        Request::Forget(ssid) => {
            let network = s.networks.iter_mut().find(|n| n.ssid == ssid).ok_or("out of range")?;
            if !network.known {
                return Err("not saved".into());
            }
            network.known = false;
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
    let list = |key| v.get(key).items().iter();
    Snapshot {
        available: v.get("available").as_bool().unwrap_or(true),
        state: v.known(
            "state",
            &["connected", "connecting", "disconnected", "asleep"],
            "connected",
        ),
        connectivity: v.known(
            "connectivity",
            &["full", "limited", "portal", "none", "unknown"],
            "full",
        ),
        primary: v.string("primary"),
        links: list("links").map(link_of).collect(),
        has_wifi: v.get("has_wifi").as_bool().unwrap_or(true),
        wifi_enabled: v.get("wifi_enabled").as_bool().unwrap_or(true),
        networks: list("networks").map(network_of).collect(),
        connections: list("connections").map(profile_of).collect(),
        rx_rate: v.get("rx_rate").as_f64(),
        tx_rate: v.get("tx_rate").as_f64(),
    }
}

const KINDS: &[&str] = &["wifi", "ethernet", "vpn", "other"];

fn link_of(v: &Value) -> Link {
    Link {
        id: v.string("id").unwrap_or_default(),
        kind: v.known("kind", KINDS, "other"),
        name: v.string("name").unwrap_or_default(),
        device: v.string("device"),
        strength: v.get("strength").as_f64(),
        addresses: v.strings("addresses"),
        gateway: v.string("gateway"),
        dns: v.strings("dns"),
        hw_address: v.string("hw_address"),
    }
}

fn network_of(v: &Value) -> Network {
    Network {
        ssid: v.string("ssid").unwrap_or_default(),
        strength: v.get("strength").as_f64(),
        security: v.known("security", &["open", "wep", "wpa2", "wpa3", "enterprise"], "open"),
        band: (!v.get("band").is_null()).then(|| v.known("band", &["2.4", "5", "6"], "5")),
        active: v.get("active").as_bool().unwrap_or(false),
        known: v.get("known").as_bool().unwrap_or(false),
    }
}

fn profile_of(v: &Value) -> Profile {
    Profile {
        id: v.string("id").unwrap_or_default(),
        name: v.string("name").unwrap_or_default(),
        kind: v.known("kind", KINDS, "other"),
        active: v.get("active").as_bool().unwrap_or(false),
    }
}
