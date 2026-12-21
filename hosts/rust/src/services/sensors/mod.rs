// Hardware sensors (services.md, `svc.sensors`): every hwmon chip's temperatures, fans, voltages,
// currents and power, read through a backend. `Chips` is the real one; the fake is for
// `lunebar --test`.
mod chips;
pub mod fake;
mod hwmon;
mod service;
#[cfg(test)]
mod sysfs;

use std::time::Duration;

pub use chips::Chips;
pub use service::SensorsService;
pub(crate) use service::check_option;

/// How often to read, until `services.sensors.interval` says.
pub const DEFAULT_INTERVAL: Duration = Duration::from_secs(2);

use crate::services::core::source::Source;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Kind {
    #[default]
    Temperature,
    Fan,
    Voltage,
    Current,
    Power,
}

impl Kind {
    pub fn name(self) -> &'static str {
        match self {
            Kind::Temperature => "temperature",
            Kind::Fan => "fan",
            Kind::Voltage => "voltage",
            Kind::Current => "current",
            Kind::Power => "power",
        }
    }
}

/// One input of a chip, in °C, rpm, V, A or W.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Reading {
    /// `<chip>/<input>`: `k10temp/temp1`; the chip with `@<device>` when two share a name.
    pub id: String,
    /// The chip's name: `k10temp`, `amdgpu`, `nvme`.
    pub chip: String,
    /// The driver's label (`Tctl`), else the input's name (`temp1`).
    pub label: String,
    pub kind: Kind,
    pub value: f64,
    /// `_max`, or a power's `_cap`.
    pub high: Option<f64>,
    pub critical: Option<f64>,
}

/// The last readings, chips by name, each chip's by kind then number.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Snapshot {
    pub readings: Vec<Reading>,
}

pub trait Backend: Source<Snapshot = Snapshot, Follow = bool> {
    /// How often to read (`services.sensors.interval`).
    fn set_interval(&self, every: Duration);
}
