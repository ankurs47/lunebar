// The network (services.md, `svc.network`): NetworkManager's state, its active connections, the
// Wi-Fi networks around and the saved profiles, read and changed through a backend. NetworkManager
// over D-Bus is the real one; the fake is for `lunebar --test`.
mod convert;
pub mod fake;
mod nm;
#[cfg(test)]
mod profile_calls;
pub(crate) mod profiles;
mod rates;
mod service;

use futures_util::future::LocalBoxFuture;

pub use nm::NetworkManager;
pub use service::NetworkService;

use crate::services::core::source::Source;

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
    /// Wi-Fi only.
    pub strength: Option<f64>,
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
    pub strength: Option<f64>,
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
    /// The primary link's bytes per second; `None` until counted.
    pub rx_rate: Option<f64>,
    pub tx_rate: Option<f64>,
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
            rx_rate: None,
            tx_rate: None,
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
    /// Deletes a network's saved profiles, by SSID.
    Forget(String),
    /// A link, by id.
    Deactivate(String),
    /// A profile, by UUID.
    Activate(String),
    DeactivateProfile(String),
}

/// How a request ended: `Err` carries a reason a person can read.
pub type Outcome = LocalBoxFuture<'static, Result<(), String>>;

/// Connects and follows what its `Follow` says; disconnects when it says nothing.
pub trait Backend: Source<Snapshot = Snapshot, Follow = Follow> {
    fn send(&self, request: Request) -> Outcome;
}
