// The audio server (services.md, `svc.audio`): sinks, sources and the apps' streams, read and
// changed through a backend. libpulse is the real one, which pipewire-pulse serves; the fake is
// for `lunebar --test`. Levels are percentages, 100 being the device's normal volume.
mod convert;
pub mod fake;
mod pulse;
mod service;
mod tables;
mod values;
mod writes;

pub use pulse::Pulse;
pub use service::AudioService;
pub(crate) use service::check_option;

use crate::services::core::source::{Source, Write};

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Port {
    pub id: String,
    pub name: String,
    pub available: bool,
    /// What it is (`headphones`, `speaker`, `hdmi`, ...), where the server knows.
    pub kind: Option<String>,
}

/// Whether something is plugged into a device, as far as its ports tell. A device without ports
/// (network, virtual) is `Yes`; an optical output or a laptop's built-in mic can't tell.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Plugged {
    #[default]
    Yes,
    Unknown,
    No,
}

/// A sink or source; `id` is its Pulse name.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Device {
    pub id: String,
    pub name: String,
    /// The server's nickname for it (PipeWire's `node.nick`), else `name`.
    pub short_name: String,
    pub icon: Option<String>,
    /// Its `device.form_factor`: `headphone`, `headset`, `speaker`, `tv`, ...
    pub form_factor: Option<String>,
    pub volume: Option<f64>,
    pub muted: bool,
    pub ports: Vec<Port>,
    pub port: Option<String>,
    pub plugged: Plugged,
}

/// An app's playback or recording stream; `id` is its Pulse index.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Stream {
    pub id: u32,
    pub app: Option<String>,
    pub app_id: Option<String>,
    pub title: Option<String>,
    /// `None` for a stream with no volume of its own.
    pub volume: Option<f64>,
    pub muted: bool,
    /// The sink or source it plays on or records from, by id.
    pub device: Option<String>,
}

/// What the server last told the backend. Kept while disconnected, so a feed that stops keeps
/// its values (services.md, "Stopped is not empty").
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Snapshot {
    pub available: bool,
    /// The default if it's listed, else the first listed.
    pub default_sink: Option<String>,
    pub default_source: Option<String>,
    /// By name, then id; monitor sources and unplugged devices left out.
    pub sinks: Vec<Device>,
    pub sources: Vec<Device>,
    /// In the order they appeared.
    pub streams: Vec<Stream>,
    /// Streams recording from a real source, not a monitor.
    pub recordings: Vec<Stream>,
}

#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub enum Target {
    Sink(String),
    Source(String),
    Stream(u32),
    Recording(u32),
}

#[derive(Clone, Debug, PartialEq)]
pub enum Request {
    Volume(Target, f64),
    Mute(Target, bool),
    /// Only for sinks and sources.
    Port(Target, String),
    /// Only for sinks and sources.
    MakeDefault(Target),
    /// A stream or recording to the sink or source named.
    Move(Target, String),
}

/// What the backend follows while connected.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Follow {
    pub devices: bool,
    pub streams: bool,
}

/// Connects and follows what its `Follow` says; disconnects when it says nothing.
pub trait Backend: Source<Snapshot = Snapshot, Follow = Follow> {
    /// Sends `request`, the write ending once the server has answered.
    fn send(&self, request: Request) -> Write;
}
