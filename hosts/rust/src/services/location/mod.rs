// Where the machine is (services.md, `svc.location`): GeoClue's fix, or else the coordinates of
// the system time zone's principal city, read through a backend. The locator is the real one;
// the fake is for `lunebar --test`.
pub mod fake;
mod geoclue;
mod locator;
#[cfg(test)]
mod mock;
mod service;
mod time_zone;
mod zones;

pub use locator::{Locator, Settings};
pub use service::LocationService;

use crate::services::core::source::Source;

/// Which source answered.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Origin {
    GeoClue,
    TimeZone,
}

impl Origin {
    pub fn as_str(self) -> &'static str {
        match self {
            Self::GeoClue => "geoclue",
            Self::TimeZone => "time_zone",
        }
    }
}

/// A location: degrees, and the radius in metres it's good to, when known.
#[derive(Clone, Debug, PartialEq)]
pub struct Fix {
    pub latitude: f64,
    pub longitude: f64,
    pub accuracy: Option<f64>,
    pub origin: Origin,
}

/// The last answer; `None` when no source knows. Kept while stopped.
pub type Snapshot = Option<Fix>;

/// Locates while its `Follow` holds.
pub trait Backend: Source<Snapshot = Snapshot, Follow = bool> {}

impl<T: Source<Snapshot = Snapshot, Follow = bool>> Backend for T {}
