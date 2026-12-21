// The batteries UPower reports (services.md, `svc.battery`): its display device, which stands for
// the laptop's battery, and every device with one (mouse, keyboard, headset), read through a
// backend. UPower over D-Bus is the real one; the fake is for `lunebar --test`.
mod convert;
pub mod fake;
mod service;
mod upower;

pub use service::BatteryService;
pub use upower::UPower;

use crate::services::core::source::Source;

/// One UPower device, with UPower's numbers already named.
#[derive(Clone, Debug, PartialEq)]
pub struct Device {
    /// Its D-Bus path.
    pub id: String,
    /// `"battery"` for a laptop's, `"mouse"`, `"keyboard"`, `"line_power"` for the AC adapter, ...
    pub kind: &'static str,
    pub present: bool,
    /// Its model, if it says.
    pub name: Option<String>,
    pub percent: Option<f64>,
    /// `"charging"`, `"discharging"`, `"full"`, `"not_charging"`, `"empty"` or `"unknown"`.
    pub state: &'static str,
    /// Seconds; `None` when UPower doesn't know.
    pub time_to_empty: Option<f64>,
    pub time_to_full: Option<f64>,
    /// Watts; `None` when unknown.
    pub rate: Option<f64>,
    pub icon: Option<String>,
}

impl Default for Device {
    fn default() -> Self {
        Self {
            id: String::new(),
            kind: "unknown",
            present: false,
            name: None,
            percent: None,
            state: "unknown",
            time_to_empty: None,
            time_to_full: None,
            rate: None,
            icon: None,
        }
    }
}

/// What UPower last told the backend. Kept while stopped, so a feed that stops keeps its values
/// (services.md, "Stopped is not empty").
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Snapshot {
    pub on_battery: bool,
    /// The display device; `None` while UPower isn't running.
    pub display: Option<Device>,
    /// Every other device, in the order UPower listed them.
    pub devices: Vec<Device>,
}

/// Follows UPower while its `Follow` holds.
pub trait Backend: Source<Snapshot = Snapshot, Follow = bool> {}

impl<T: Source<Snapshot = Snapshot, Follow = bool>> Backend for T {}
