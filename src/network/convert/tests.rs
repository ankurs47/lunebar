use super::*;
use glib::variant::ToVariant;

fn object(path: &str) -> glib::Variant {
    ObjectPath::try_from(path.to_owned()).expect("an object path").to_variant()
}

fn objects(list: &[&str]) -> glib::Variant {
    let paths: Vec<ObjectPath> =
        list.iter().map(|p| ObjectPath::try_from((*p).to_owned()).expect("a path")).collect();
    paths.to_variant()
}

fn props(entries: Vec<(&str, glib::Variant)>) -> Props {
    entries.into_iter().map(|(k, v)| (k.to_owned(), v)).collect()
}

fn record(entries: Vec<(&str, glib::Variant)>) -> HashMap<String, glib::Variant> {
    props(entries)
}

fn ap(ssid: &str, strength: u8, mhz: u32, rsn: u32) -> Props {
    props(vec![
        ("Ssid", ssid.as_bytes().to_vec().to_variant()),
        ("Strength", strength.to_variant()),
        ("Frequency", mhz.to_variant()),
        ("Flags", 1u32.to_variant()),
        ("WpaFlags", 0u32.to_variant()),
        ("RsnFlags", rsn.to_variant()),
    ])
}

/// A machine on Wi-Fi with a VPN up, an unplugged Ethernet port, loopback, three access points
/// (two of one SSID) and two saved profiles.
fn model() -> Model {
    let mut m = Model { available: true, ..Model::default() };
    m.root = props(vec![
        ("State", 70u32.to_variant()),
        ("Connectivity", 4u32.to_variant()),
        ("PrimaryConnection", object("/AC/wifi")),
        ("ActiveConnections", objects(&["/AC/lo", "/AC/vpn", "/AC/wifi"])),
        ("Devices", objects(&["/D/wlan", "/D/eth", "/D/lo"])),
        ("WirelessEnabled", true.to_variant()),
    ]);
    let device = |kind: u32, interface: &str, mac: &str| {
        props(vec![
            ("DeviceType", kind.to_variant()),
            ("Interface", interface.to_variant()),
            ("HwAddress", mac.to_variant()),
        ])
    };
    m.devices.insert("/D/wlan".into(), device(2, "wlp5s0", "AA:BB"));
    m.devices.insert("/D/eth".into(), device(1, "enp6s0", "CC:DD"));
    m.devices.insert("/D/lo".into(), device(32, "lo", ""));
    m.wireless.insert(
        "/D/wlan".into(),
        props(vec![
            ("AccessPoints", objects(&["/AP/1", "/AP/2", "/AP/3", "/AP/hidden"])),
            ("ActiveAccessPoint", object("/AP/2")),
        ]),
    );
    let active = |id: &str, kind: &str, uuid: &str, device: &[&str], ip4: &str, ap: &str| {
        props(vec![
            ("Id", id.to_variant()),
            ("Type", kind.to_variant()),
            ("Uuid", uuid.to_variant()),
            ("Devices", objects(device)),
            ("Ip4Config", object(ip4)),
            ("SpecificObject", object(ap)),
        ])
    };
    m.active.insert("/AC/lo".into(), active("lo", "loopback", "u-lo", &["/D/lo"], "/", "/"));
    m.active.insert("/AC/vpn".into(), active("Work", "vpn", "u-vpn", &[], "/", "/"));
    m.active
        // Roamed: the connection still names the access point it started on.
        .insert(
            "/AC/wifi".into(),
            active("Home", "802-11-wireless", "u-home", &["/D/wlan"], "/IP/1", "/AP/1"),
        );
    m.ip4.insert(
        "/IP/1".into(),
        props(vec![
            (
                "AddressData",
                vec![record(vec![
                    ("address", "192.168.1.20".to_variant()),
                    ("prefix", 24u32.to_variant()),
                ])]
                .to_variant(),
            ),
            ("Gateway", "192.168.1.1".to_variant()),
            (
                "NameserverData",
                vec![record(vec![("address", "1.1.1.1".to_variant())])].to_variant(),
            ),
        ]),
    );
    m.access_points.insert("/AP/1".into(), ap("Home", 40, 2437, 0x100));
    m.access_points.insert("/AP/2".into(), ap("Home", 70, 5180, 0x100));
    m.access_points.insert("/AP/3".into(), ap("Cafe", 90, 2412, 0));
    m.access_points.insert("/AP/hidden".into(), ap("\0\0", 99, 2412, 0x100));
    let profile = |uuid: &str, name: &str, kind: &str, ssid: Option<&str>| Settings {
        uuid: uuid.into(),
        name: name.into(),
        kind: kind.into(),
        ssid: ssid.map(Into::into),
    };
    m.profiles.insert("/S/1".into(), profile("u-home", "Home", "802-11-wireless", Some("Home")));
    m.profiles.insert("/S/2".into(), profile("u-vpn", "Work", "vpn", None));
    m.profiles.insert("/S/3".into(), profile("u-lo", "lo", "loopback", None));
    m
}

#[test]
fn the_state_and_the_links_primary_first_loopback_left_out() {
    let s = snapshot(&model());
    assert_eq!(
        (s.state, s.connectivity, s.has_wifi, s.wifi_enabled),
        ("connected", "full", true, true)
    );
    assert_eq!(s.primary.as_deref(), Some("/AC/wifi"));
    let ids: Vec<&str> = s.links.iter().map(|l| l.id.as_str()).collect();
    assert_eq!(ids, ["/AC/wifi", "/AC/vpn"]);
    let wifi = &s.links[0];
    assert_eq!(
        (wifi.kind, wifi.name.as_str(), wifi.device.as_deref()),
        ("wifi", "Home", Some("wlp5s0"))
    );
    assert_eq!(wifi.strength, 70.0, "the device's active access point's");
    assert_eq!(wifi.addresses, ["192.168.1.20/24"]);
    assert_eq!(
        (wifi.gateway.as_deref(), wifi.dns.clone()),
        (Some("192.168.1.1"), vec!["1.1.1.1".to_owned()])
    );
    assert_eq!(wifi.hw_address.as_deref(), Some("AA:BB"));
    let vpn = &s.links[1];
    assert_eq!((vpn.kind, vpn.device.clone()), ("vpn", None));
    assert!(vpn.strength.is_nan() && vpn.addresses.is_empty());
}

#[test]
fn networks_are_one_per_ssid_active_first_hidden_left_out() {
    let s = snapshot(&model());
    let shown: Vec<_> = s
        .networks
        .iter()
        .map(|n| (n.ssid.as_str(), n.strength, n.security, n.band, n.active, n.known))
        .collect();
    assert_eq!(
        shown,
        [
            ("Home", 70.0, "wpa2", Some("5"), true, true),
            ("Cafe", 90.0, "wep", Some("2.4"), false, false)
        ]
    );
}

#[test]
fn profiles_are_by_name_with_their_activity() {
    let s = snapshot(&model());
    let shown: Vec<(&str, &str, bool)> =
        s.connections.iter().map(|p| (p.name.as_str(), p.kind, p.active)).collect();
    assert_eq!(shown, [("Home", "wifi", true), ("Work", "vpn", true)]);
}

#[test]
fn wanted_follows_what_the_model_names() {
    let m = model();
    let all = wanted(&m, true);
    assert_eq!(all.wireless, BTreeSet::from(["/D/wlan".to_owned()]));
    assert_eq!(all.ip4, BTreeSet::from(["/IP/1".to_owned()]));
    assert_eq!(all.access_points.len(), 4);
    assert_eq!(
        wanted(&m, false).access_points,
        BTreeSet::from(["/AP/2".to_owned()]),
        "the active only"
    );
}

#[test]
fn security_from_flags() {
    assert_eq!(security(0, 0, 0), "open");
    assert_eq!(security(1, 0, 0), "wep");
    assert_eq!(security(1, 0, 0x100), "wpa2");
    assert_eq!(security(1, 0, 0x400), "wpa3");
    assert_eq!(security(1, 0, 0x500), "wpa3", "WPA2/WPA3 transition");
    assert_eq!(security(1, 0x200, 0), "enterprise");
    assert_eq!(security(0, 0, 0x800), "open", "Enhanced Open");
}

#[test]
fn without_networkmanager_everything_is_neutral() {
    // A model whose root went quiet still has its profiles and devices cached.
    let s = snapshot(&Model { available: false, ..model() });
    assert_eq!((s.available, s.state, s.connectivity), (false, "disconnected", "unknown"));
    assert!(s.links.is_empty() && s.networks.is_empty() && s.connections.is_empty());
    assert!(s.primary.is_none() && !s.has_wifi && !s.wifi_enabled && s.rx_rate.is_nan());
}

#[test]
fn a_profiles_settings_are_read_from_its_reply() {
    let connection = record(vec![
        ("id", "Home".to_variant()),
        ("uuid", "u-1".to_variant()),
        ("type", "802-11-wireless".to_variant()),
    ]);
    let wireless = record(vec![("ssid", b"Home".to_vec().to_variant())]);
    let all = HashMap::from([
        ("connection".to_owned(), connection),
        ("802-11-wireless".to_owned(), wireless),
    ]);
    let s = settings(&all).expect("settings");
    assert_eq!(
        (s.uuid.as_str(), s.name.as_str(), s.ssid.as_deref()),
        ("u-1", "Home", Some("Home"))
    );
    assert_eq!(settings(&HashMap::new()), None);
}

#[test]
fn a_new_wifi_profile_takes_a_password_where_it_needs_one() {
    let open = new_wifi("Cafe", "open", None).expect("open");
    assert!(!open.contains_key("802-11-wireless-security"));
    assert_eq!(new_wifi("Home", "wpa2", None), Err("needs a password".to_owned()));
    let secured = new_wifi("Home", "wpa3", Some("hunter22")).expect("wpa3");
    let security = &secured["802-11-wireless-security"];
    assert_eq!(security["key-mgmt"].get::<String>().as_deref(), Some("sae"));
    assert_eq!(
        new_wifi("Corp", "enterprise", Some("x")),
        Err("needs the connection editor".to_owned())
    );
}
