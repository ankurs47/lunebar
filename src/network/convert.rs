// NetworkManager's objects as the snapshot: a `Model` holds each object's properties as gio cached
// them, by D-Bus path, and the functions here read it. Pure, so the D-Bus side only fills the
// model, and `wanted` says which objects it should follow next.
use std::collections::{BTreeMap, BTreeSet, HashMap};

use gtk::glib::{self, variant::FromVariant, variant::ObjectPath};

use super::{Link, Network, Profile, Snapshot};

/// One object's properties, by name.
pub type Props = HashMap<String, glib::Variant>;

/// A saved profile's settings that matter here (from `GetSettings`).
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Settings {
    pub uuid: String,
    pub name: String,
    /// NetworkManager's type, such as `802-11-wireless`.
    pub kind: String,
    pub ssid: Option<String>,
}

#[derive(Debug, Default)]
pub struct Model {
    pub available: bool,
    pub root: Props,
    pub devices: BTreeMap<String, Props>,
    /// The `Device.Wireless` properties of the Wi-Fi devices, by the device's path.
    pub wireless: BTreeMap<String, Props>,
    pub active: BTreeMap<String, Props>,
    pub ip4: BTreeMap<String, Props>,
    pub access_points: BTreeMap<String, Props>,
    /// By the profile's path.
    pub profiles: BTreeMap<String, Settings>,
}

/// The objects to follow, by path.
#[derive(Debug, Default, PartialEq)]
pub struct Wanted {
    pub devices: BTreeSet<String>,
    pub wireless: BTreeSet<String>,
    pub active: BTreeSet<String>,
    pub ip4: BTreeSet<String>,
    pub access_points: BTreeSet<String>,
}

const WIFI_DEVICE: u32 = 2;

/// What the model names: the devices and active connections, the Wi-Fi devices' interfaces, the
/// active connections' IPv4 configs, and access points: every one with `all_access_points` (the
/// networks feed), else only the active ones (for the signal).
pub fn wanted(m: &Model, all_access_points: bool) -> Wanted {
    let wifi = |path: &String| number(&m.devices, path, "DeviceType") == Some(WIFI_DEVICE);
    let devices: BTreeSet<String> = paths(&m.root, "Devices").into_iter().collect();
    let access_points = m.wireless.values().flat_map(|w| {
        if all_access_points {
            paths(w, "AccessPoints")
        } else {
            path(w, "ActiveAccessPoint").into_iter().collect()
        }
    });
    Wanted {
        wireless: devices.iter().filter(|p| wifi(p)).cloned().collect(),
        devices,
        active: paths(&m.root, "ActiveConnections").into_iter().collect(),
        ip4: m.active.values().filter_map(|a| path(a, "Ip4Config")).collect(),
        access_points: access_points.collect(),
    }
}

/// The snapshot the model makes, without the rates.
pub fn snapshot(m: &Model) -> Snapshot {
    if !m.available {
        return Snapshot::default();
    }
    let primary = path(&m.root, "PrimaryConnection").filter(|p| is_link(m, p));
    Snapshot {
        available: true,
        state: state(get(&m.root, "State").unwrap_or(0)),
        connectivity: connectivity(get(&m.root, "Connectivity").unwrap_or(0)),
        links: links(m, primary.as_deref()),
        primary,
        has_wifi: !m.wireless.is_empty()
            || m.devices.values().any(|d| get::<u32>(d, "DeviceType") == Some(WIFI_DEVICE)),
        wifi_enabled: get(&m.root, "WirelessEnabled").unwrap_or(false),
        networks: networks(m),
        connections: profiles(m),
        ..Snapshot::default()
    }
}

/// The active connections worth showing, the primary first.
fn links(m: &Model, primary: Option<&str>) -> Vec<Link> {
    let mut list: Vec<Link> = paths(&m.root, "ActiveConnections")
        .iter()
        .filter(|p| is_link(m, p))
        .filter_map(|p| link(m, p))
        .collect();
    list.sort_by_key(|l| Some(l.id.as_str()) != primary);
    list
}

// Loopback and Wi-Fi P2P are NetworkManager's own bookkeeping, not connections a person made.
fn is_link(m: &Model, path: &str) -> bool {
    m.active
        .get(path)
        .and_then(|a| get::<String>(a, "Type"))
        .is_some_and(|t| t != "loopback" && t != "wifi-p2p")
}

fn link(m: &Model, id: &str) -> Option<Link> {
    let active = m.active.get(id)?;
    let device_path = paths(active, "Devices").into_iter().next();
    let device = device_path.as_ref().and_then(|d| m.devices.get(d));
    let ip4 = path(active, "Ip4Config").and_then(|p| m.ip4.get(&p));
    // The device's active access point; the connection's own may be stale after roaming.
    let access_point = device_path
        .as_ref()
        .and_then(|d| m.wireless.get(d))
        .and_then(|w| path(w, "ActiveAccessPoint"))
        .or_else(|| path(active, "SpecificObject"));
    let strength = access_point
        .and_then(|ap| m.access_points.get(&ap))
        .and_then(|ap| get::<u8>(ap, "Strength"))
        .map_or(f64::NAN, f64::from);
    let kind = kind(&get::<String>(active, "Type").unwrap_or_default());
    Some(Link {
        id: id.to_owned(),
        kind,
        name: get(active, "Id").unwrap_or_default(),
        device: device.and_then(|d| text(d, "Interface")),
        strength: if kind == "wifi" { strength } else { f64::NAN },
        addresses: ip4.map(addresses).unwrap_or_default(),
        gateway: ip4.and_then(|c| text(c, "Gateway")),
        dns: ip4.map(nameservers).unwrap_or_default(),
        hw_address: device.and_then(|d| text(d, "HwAddress")),
    })
}

fn addresses(ip4: &Props) -> Vec<String> {
    records(ip4, "AddressData")
        .iter()
        .filter_map(|a| {
            let address = a.get("address")?.get::<String>()?;
            let prefix = a.get("prefix")?.get::<u32>()?;
            Some(format!("{address}/{prefix}"))
        })
        .collect()
}

fn nameservers(ip4: &Props) -> Vec<String> {
    records(ip4, "NameserverData")
        .iter()
        .filter_map(|n| n.get("address")?.get::<String>())
        .collect()
}

/// The networks around, one per SSID (its strongest access point), hidden ones left out; active
/// first, then by strength, then by SSID.
fn networks(m: &Model) -> Vec<Network> {
    let active: BTreeSet<String> =
        m.wireless.values().filter_map(|w| path(w, "ActiveAccessPoint")).collect();
    let known: BTreeSet<&str> = m.profiles.values().filter_map(|p| p.ssid.as_deref()).collect();
    let mut by_ssid: BTreeMap<String, Network> = BTreeMap::new();
    for (path, ap) in &m.access_points {
        let Some(n) = network(ap, active.contains(path), &known) else { continue };
        let entry = by_ssid.entry(n.ssid.clone()).or_insert_with(|| n.clone());
        let active = entry.active || n.active;
        if n.strength > entry.strength {
            *entry = n;
        }
        entry.active = active;
    }
    let mut list: Vec<Network> = by_ssid.into_values().collect();
    list.sort_by(|a, b| {
        b.active.cmp(&a.active).then(b.strength.total_cmp(&a.strength)).then(a.ssid.cmp(&b.ssid))
    });
    list
}

fn network(ap: &Props, active: bool, known: &BTreeSet<&str>) -> Option<Network> {
    let ssid = ssid(&get::<Vec<u8>>(ap, "Ssid")?)?;
    Some(Network {
        strength: get::<u8>(ap, "Strength").map_or(f64::NAN, f64::from),
        security: security(
            get(ap, "Flags").unwrap_or(0),
            get(ap, "WpaFlags").unwrap_or(0),
            get(ap, "RsnFlags").unwrap_or(0),
        ),
        band: band(get(ap, "Frequency").unwrap_or(0)),
        active,
        known: known.contains(ssid.as_str()),
        ssid,
    })
}

/// An SSID as text; `None` for a hidden network (empty, or all zero bytes).
pub fn ssid(bytes: &[u8]) -> Option<String> {
    if bytes.iter().all(|b| *b == 0) {
        return None;
    }
    Some(String::from_utf8_lossy(bytes).into_owned())
}

// NM_802_11_AP_SEC_KEY_MGMT_*, in WpaFlags and RsnFlags.
const KEY_PSK: u32 = 0x100;
const KEY_802_1X: u32 = 0x200;
const KEY_SAE: u32 = 0x400;
const KEY_EAP_SUITE_B: u32 = 0x2000;
// NM_802_11_AP_FLAGS_PRIVACY: encryption without WPA, which is WEP.
const PRIVACY: u32 = 0x1;

/// A network's security from its access point's flags. A WPA2/WPA3 transition network is WPA3;
/// Enhanced Open (OWE) needs no password, so it's open.
pub fn security(flags: u32, wpa: u32, rsn: u32) -> &'static str {
    let keys = wpa | rsn;
    if keys & (KEY_802_1X | KEY_EAP_SUITE_B) != 0 {
        "enterprise"
    } else if rsn & KEY_SAE != 0 {
        "wpa3"
    } else if keys & KEY_PSK != 0 {
        "wpa2"
    } else if keys == 0 && flags & PRIVACY != 0 {
        "wep"
    } else {
        "open"
    }
}

fn band(mhz: u32) -> Option<&'static str> {
    match mhz {
        2400..=2500 => Some("2.4"),
        4900..=5900 => Some("5"),
        5925..=7125 => Some("6"),
        _ => None,
    }
}

/// The saved profiles, by name; NetworkManager's own (loopback) left out.
fn profiles(m: &Model) -> Vec<Profile> {
    let active: BTreeSet<String> = m.active.values().filter_map(|a| get(a, "Uuid")).collect();
    let mut list: Vec<Profile> = m
        .profiles
        .values()
        .filter(|s| s.kind != "loopback")
        .map(|s| Profile {
            id: s.uuid.clone(),
            name: s.name.clone(),
            kind: kind(&s.kind),
            active: active.contains(&s.uuid),
        })
        .collect();
    list.sort_by(|a, b| a.name.cmp(&b.name).then(a.id.cmp(&b.id)));
    list
}

/// The settings that matter from a profile's `GetSettings` reply (`a{sa{sv}}`, by setting name).
pub fn settings(all: &HashMap<String, HashMap<String, glib::Variant>>) -> Option<Settings> {
    let connection = all.get("connection")?;
    let text = |key: &str| connection.get(key)?.get::<String>();
    let ssid = all
        .get("802-11-wireless")
        .and_then(|w| w.get("ssid")?.get::<Vec<u8>>())
        .and_then(|bytes| ssid(&bytes));
    Some(Settings {
        uuid: text("uuid")?,
        name: text("id").unwrap_or_default(),
        kind: text("type")?,
        ssid,
    })
}

/// A new Wi-Fi profile's settings for `AddAndActivateConnection`: NetworkManager fills in the
/// rest. Enterprise and WEP networks need more than a password, so the editor.
pub fn new_wifi(
    ssid: &str,
    security: &str,
    password: Option<&str>,
) -> Result<HashMap<String, HashMap<String, glib::Variant>>, String> {
    use glib::variant::ToVariant;
    let wireless = HashMap::from([("ssid".to_owned(), ssid.as_bytes().to_vec().to_variant())]);
    let mut all = HashMap::from([("802-11-wireless".to_owned(), wireless)]);
    let key_mgmt = match security {
        "open" => return Ok(all),
        "wpa2" => "wpa-psk",
        "wpa3" => "sae",
        _ => return Err("needs the connection editor".into()),
    };
    let password = password.filter(|p| !p.is_empty()).ok_or("needs a password")?;
    let secured = HashMap::from([
        ("key-mgmt".to_owned(), key_mgmt.to_variant()),
        ("psk".to_owned(), password.to_variant()),
    ]);
    all.insert("802-11-wireless-security".to_owned(), secured);
    Ok(all)
}

/// A connection type in the service's words.
pub fn kind(nm_type: &str) -> &'static str {
    match nm_type {
        "802-11-wireless" => "wifi",
        "802-3-ethernet" => "ethernet",
        "vpn" | "wireguard" => "vpn",
        _ => "other",
    }
}

// NMState.
fn state(n: u32) -> &'static str {
    match n {
        10 => "asleep",
        40 => "connecting",
        50..=70 => "connected",
        _ => "disconnected",
    }
}

// NMConnectivityState.
fn connectivity(n: u32) -> &'static str {
    match n {
        1 => "none",
        2 => "portal",
        3 => "limited",
        4 => "full",
        _ => "unknown",
    }
}

pub fn get<T: FromVariant>(props: &Props, name: &str) -> Option<T> {
    props.get(name)?.get()
}

fn text(props: &Props, name: &str) -> Option<String> {
    get::<String>(props, name).filter(|s| !s.is_empty())
}

fn number(objects: &BTreeMap<String, Props>, path: &str, name: &str) -> Option<u32> {
    get(objects.get(path)?, name)
}

/// An object path property; `None` for NetworkManager's "none", `/`.
pub fn path(props: &Props, name: &str) -> Option<String> {
    get::<ObjectPath>(props, name).map(|p| p.as_str().to_owned()).filter(|p| p != "/")
}

fn paths(props: &Props, name: &str) -> Vec<String> {
    get::<Vec<ObjectPath>>(props, name)
        .unwrap_or_default()
        .into_iter()
        .map(|p| p.as_str().to_owned())
        .collect()
}

fn records(props: &Props, name: &str) -> Vec<HashMap<String, glib::Variant>> {
    get(props, name).unwrap_or_default()
}

#[cfg(test)]
mod tests;
