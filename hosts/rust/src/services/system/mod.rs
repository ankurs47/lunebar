// The machine's load (services.md, `svc.system`): CPU, memory, load, uptime, disks and the busiest
// processes, from /proc (through procfs), cpufreq and statvfs, read through a backend.
// `Monitor` is the real one; the fake is for `lunebar --test`.
mod disks;
pub mod fake;
mod monitor;
mod proc;
mod processes;
mod reading;
mod service;

use std::time::Duration;

pub use disks::Disk;
pub use monitor::Monitor;
pub use proc::Memory;
pub use processes::Process;
pub use service::SystemService;
pub(crate) use service::check_option;

use crate::services::core::source::Source;

/// One core: its number's name (`cpu3`), its usage over the last tick, its clock.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Core {
    pub id: String,
    /// Percent; `None` until two readings.
    pub usage: Option<f64>,
    /// Hz; `None` without cpufreq (most VMs).
    pub frequency: Option<f64>,
}

/// What the last readings found. Kept while stopped, so a feed that stops keeps its values
/// (services.md, "Stopped is not empty"); `cpu_history` alone is cleared when reading starts again.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Snapshot {
    /// /proc/stat could be read.
    pub available: bool,
    /// Percent of all cores; `None` until two readings.
    pub cpu: Option<f64>,
    /// The last `HISTORY` values of `cpu`, oldest first.
    pub cpu_history: Vec<f64>,
    pub cpu_model: Option<String>,
    /// Online cores (hardware threads).
    pub threads: Option<u32>,
    pub memory: Option<Memory>,
    pub load: Option<[f64; 3]>,
    /// Seconds since boot.
    pub uptime: Option<f64>,
    /// By number.
    pub cores: Vec<Core>,
    /// The cores' average clock, Hz.
    pub cpu_frequency: Option<f64>,
    /// By mount path.
    pub disks: Vec<Disk>,
    /// The busiest, most first.
    pub processes: Vec<Process>,
}

/// How many readings `cpu_history` keeps.
pub const HISTORY: usize = 60;

/// How often to read, until `services.system.interval` says.
pub const DEFAULT_INTERVAL: Duration = Duration::from_secs(2);

/// Which feeds run (services.md, "Lifecycle").
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Follow {
    pub totals: bool,
    pub details: bool,
    pub processes: bool,
}

pub trait Backend: Source<Snapshot = Snapshot, Follow = Follow> {
    /// How often to read (`services.system.interval`).
    fn set_interval(&self, every: Duration);
}
