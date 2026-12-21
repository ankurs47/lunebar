// The media players on the session bus (services.md, `svc.media`): MPRIS players, their metadata,
// controls and position, read and driven through a backend. D-Bus is the real one; the fake is for
// `lunebar --test`.
mod convert;
mod current;
pub mod fake;
mod mpris;
mod service;
mod values;
mod writes;

use std::time::Instant;

pub use current::Current;
pub use mpris::Mpris;
pub use service::MediaService;

use crate::services::core::source::{Source, Write};

/// What a player lets a client do, from MPRIS's `Can*` properties.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Can {
    pub play: bool,
    pub pause: bool,
    pub next: bool,
    pub previous: bool,
    pub seek: bool,
    pub raise: bool,
}

/// A reading of the player's position, and when it was read: the service adds the time since, at
/// the player's rate, while it plays.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Position {
    pub seconds: f64,
    pub at: Instant,
}

/// One MPRIS player; `id` is its bus name.
#[derive(Clone, Debug, PartialEq)]
pub struct Player {
    pub id: String,
    /// Its `Identity`, else the bus name without `org.mpris.MediaPlayer2.`.
    pub name: String,
    /// Its desktop entry's id (`spotify`), for `bar.icon.app`.
    pub app_id: Option<String>,
    /// `"playing"`, `"paused"` or `"stopped"`.
    pub status: &'static str,
    pub title: Option<String>,
    /// The artists, joined.
    pub artist: Option<String>,
    pub album: Option<String>,
    /// A `file://` or `https://` URL.
    pub art_url: Option<String>,
    /// Seconds; `None` for a stream with no end.
    pub length: Option<f64>,
    /// Percent; `None` when the player doesn't say.
    pub volume: Option<f64>,
    pub shuffle: Option<bool>,
    /// `"none"`, `"track"` or `"playlist"`; `None` when the player can't repeat.
    pub repeat: Option<&'static str>,
    pub rate: f64,
    pub can: Can,
    /// Read while the position feed runs.
    pub position: Option<Position>,
}

impl Default for Player {
    fn default() -> Self {
        Self {
            id: String::new(),
            name: String::new(),
            app_id: None,
            status: "stopped",
            title: None,
            artist: None,
            album: None,
            art_url: None,
            length: None,
            volume: None,
            shuffle: None,
            repeat: None,
            rate: 1.0,
            can: Can::default(),
            position: None,
        }
    }
}

/// What the session bus last told the backend. Kept while stopped, so a feed that stops keeps its
/// values (services.md, "Stopped is not empty").
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Snapshot {
    /// The session bus answers.
    pub available: bool,
    /// By name, then id.
    pub players: Vec<Player>,
    /// The id of the player the bar shows (`Current`).
    pub current: Option<String>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Command {
    Play,
    Pause,
    PlayPause,
    Stop,
    Next,
    Previous,
    Raise,
}

/// A request for the player with the id.
#[derive(Clone, Debug, PartialEq)]
pub enum Request {
    Command(String, Command),
    /// Percent.
    Volume(String, f64),
    Shuffle(String, bool),
    Repeat(String, &'static str),
    /// Seconds into the current track.
    Position(String, f64),
}

/// What the backend follows while connected: the players, and their positions.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Follow {
    pub players: bool,
    pub position: bool,
}

/// Connects and follows what its `Follow` says; disconnects when it says nothing.
pub trait Backend: Source<Snapshot = Snapshot, Follow = Follow> {
    /// Sends `request`, the write ending once the player has answered.
    fn send(&self, request: Request) -> Write;
}
