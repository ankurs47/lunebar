// Bluetooth (services.md, `svc.bluetooth`): BlueZ's first adapter and its devices, read and
// changed through a backend. BlueZ over D-Bus is the real one; the fake is for `lunebar --test`.
mod bluez;
mod convert;
pub mod fake;
mod requests;

use futures_util::future::LocalBoxFuture;

pub use bluez::Bluez;

use crate::source::Source;

/// A device the adapter knows: paired, connected, or found by a scan with a name.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Device {
    /// Its address, `AA:BB:CC:DD:EE:FF`.
    pub id: String,
    /// Its alias: the name the user gave it, else its own.
    pub name: String,
    /// BlueZ's icon name, such as `audio-headset`.
    pub icon: Option<String>,
    pub paired: bool,
    pub trusted: bool,
    pub connected: bool,
    /// A connect, disconnect or pair from Lunebar is under way.
    pub busy: bool,
    /// Percent, where the device reports it.
    pub battery: Option<f64>,
}

/// What BlueZ last told the backend. Kept while stopped (services.md, "Stopped is not empty").
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Snapshot {
    /// There is an adapter.
    pub available: bool,
    pub powered: bool,
    pub discovering: bool,
    /// Connected first, then paired, then by name.
    pub devices: Vec<Device>,
}

/// What the backend follows: the adapter and devices, and whether to scan.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Follow {
    pub devices: bool,
    pub discovery: bool,
}

impl Follow {
    pub fn any(self) -> bool {
        self.devices || self.discovery
    }
}

/// Devices by address.
#[derive(Clone, Debug, PartialEq)]
pub enum Request {
    SetPowered(bool),
    SetTrusted(String, bool),
    Connect(String),
    Disconnect(String),
    /// Pairs, then trusts it, so it may connect again on its own.
    Pair(String),
    /// Removes the device and its pairing.
    Forget(String),
}

/// How a request ended: `Err` carries a reason a person can read.
pub type Outcome = LocalBoxFuture<'static, Result<(), String>>;

/// Connects and follows what its `Follow` says; disconnects when it says nothing.
pub trait Backend: Source<Snapshot = Snapshot, Follow = Follow> {
    fn send(&self, request: Request) -> Outcome;
}
