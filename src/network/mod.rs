// The network (services.md, `svc.network`): NetworkManager's state, its active connections, the
// Wi-Fi networks around and the saved profiles, read and changed through a backend. NetworkManager
// over D-Bus is the real one; the fake is for `lunebar --test`.
mod convert;
pub mod fake;
mod nm;
mod rates;

use std::rc::Rc;

use futures_util::future::LocalBoxFuture;

pub use nm::NetworkManager;

/// An active connection.
#[derive(Clone, Debug, PartialEq)]
pub struct Link {
    /// Its D-Bus path.
    pub id: String,
    /// `"wifi"`, `"ethernet"`, `"vpn"` or `"other"`.
    pub kind: &'static str,
    /// The profile's name (for Wi-Fi, usually the SSID).
    pub name: String,
    /// Its interface, such as `wlp5s0`.
    pub device: Option<String>,
    /// Wi-Fi only; `NaN` otherwise.
    pub strength: f64,
    /// CIDRs, such as `192.168.1.20/24`.
    pub addresses: Vec<String>,
    pub gateway: Option<String>,
    pub dns: Vec<String>,
    pub hw_address: Option<String>,
}

/// A Wi-Fi network around: the strongest access point of an SSID.
#[derive(Clone, Debug, PartialEq)]
pub struct Network {
    pub ssid: String,
    pub strength: f64,
    /// `"open"`, `"wep"`, `"wpa2"`, `"wpa3"` or `"enterprise"`.
    pub security: &'static str,
    /// `"2.4"`, `"5"` or `"6"` (GHz).
    pub band: Option<&'static str>,
    pub active: bool,
    /// A saved profile has its SSID.
    pub known: bool,
}

/// A saved connection profile.
#[derive(Clone, Debug, PartialEq)]
pub struct Profile {
    /// Its UUID.
    pub id: String,
    pub name: String,
    /// As for links: `"wifi"`, `"ethernet"`, `"vpn"`, `"other"`.
    pub kind: &'static str,
    pub active: bool,
}

/// What NetworkManager last told the backend. Kept while stopped (services.md, "Stopped is not
/// empty").
#[derive(Clone, Debug, PartialEq)]
pub struct Snapshot {
    pub available: bool,
    /// `"connected"`, `"connecting"`, `"disconnected"` or `"asleep"`.
    pub state: &'static str,
    /// `"full"`, `"limited"`, `"portal"`, `"none"` or `"unknown"`.
    pub connectivity: &'static str,
    /// The link carrying the default route, by id.
    pub primary: Option<String>,
    /// Primary first.
    pub links: Vec<Link>,
    pub has_wifi: bool,
    pub wifi_enabled: bool,
    /// Active first, then by strength.
    pub networks: Vec<Network>,
    /// By name.
    pub connections: Vec<Profile>,
    /// The primary link's bytes per second; `NaN` until counted.
    pub rx_rate: f64,
    pub tx_rate: f64,
}

impl Default for Snapshot {
    fn default() -> Self {
        Self {
            available: false,
            state: "disconnected",
            connectivity: "unknown",
            primary: None,
            links: Vec::new(),
            has_wifi: false,
            wifi_enabled: false,
            networks: Vec::new(),
            connections: Vec::new(),
            rx_rate: f64::NAN,
            tx_rate: f64::NAN,
        }
    }
}

/// What the backend follows: the connection state, the Wi-Fi networks (scanning), the rates.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Follow {
    pub state: bool,
    pub networks: bool,
    pub rates: bool,
}

impl Follow {
    pub fn any(self) -> bool {
        self.state || self.networks || self.rates
    }
}

#[derive(Clone, Debug, PartialEq)]
pub enum Request {
    SetWifi(bool),
    /// Resolves when the results are in.
    Scan,
    /// A known or open network, or a secured one with its password.
    Join {
        ssid: String,
        password: Option<String>,
    },
    /// A link, by id.
    Deactivate(String),
    /// A profile, by UUID.
    Activate(String),
    DeactivateProfile(String),
}

/// How a request ended: `Err` carries a reason a person can read.
pub type Outcome = LocalBoxFuture<'static, Result<(), String>>;

pub trait Backend {
    /// Called after each change to the snapshot.
    fn listen(&self, on_change: Rc<dyn Fn()>);

    /// Connects and follows what `follow` says; disconnects when it says nothing.
    fn follow(&self, follow: Follow);

    fn snapshot(&self) -> Snapshot;

    fn send(&self, request: Request) -> Outcome;
}
