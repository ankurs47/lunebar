// Brightness (services.md, `svc.brightness`): laptop backlights from sysfs, set through logind, and
// external monitors over DDC/CI through ddcutil, read and set through a backend. `Displays` is the
// real one; the fake is for `lunebar --test`.
mod backlight;
mod ddc;
mod displays;
pub mod fake;
mod logind;
mod service;

pub use displays::Displays;
pub use service::BrightnessService;
pub(crate) use service::check_option;

use crate::services::core::source::{Source, Write};

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Kind {
    #[default]
    Backlight,
    Ddc,
}

impl Kind {
    pub fn name(self) -> &'static str {
        match self {
            Kind::Backlight => "backlight",
            Kind::Ddc => "ddc",
        }
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Display {
    /// `backlight:<name>` or `ddc:<bus>`.
    pub id: String,
    pub name: String,
    pub kind: Kind,
    /// 0–100; `None` until a monitor's first read.
    pub level: Option<u32>,
    /// The connector it shows on, when known.
    pub output: Option<String>,
}

/// Backlights first, then monitors by bus.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Snapshot {
    pub displays: Vec<Display>,
}

/// What to follow: the levels at all, and DDC/CI at the fast rate (a held `live`).
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Follow {
    pub levels: bool,
    pub live: bool,
}

pub trait Backend: Source<Snapshot = Snapshot, Follow = Follow> {
    /// Sets display `id` to `level` (0–100), the write ending once it is applied or refused.
    fn set_level(&self, id: &str, level: u32) -> Write;

    /// Whether to look for DDC/CI monitors (`services.brightness.ddc`).
    fn use_ddc(&self, on: bool);
}
