// A media backend for tests and `lunebar --test`: the test sets the snapshot and reads back what
// was followed and sent. Requests are applied to the snapshot, as a player would confirm them.
use std::time::Instant;

use super::{Backend, Can, Command, Current, Follow, Player, Position, Request, Snapshot};
use crate::services::core::source::{FakeSource, Write};
use crate::value::Value;

pub type Fake = FakeSource<Snapshot, Follow, Request>;

impl Backend for Fake {
    fn send(&self, request: Request) -> Write {
        self.record(request.clone());
        self.update(|s| apply(s, request));
        Box::pin(std::future::ready(Ok(())))
    }
}

/// A snapshot from a test's plain object: `{ available, players, current }`, players with the
/// field names of `Player` (`can` as an object; `position` in seconds, read now). Without
/// `current`, the one the service would pick.
pub fn snapshot_of(v: &Value) -> Snapshot {
    let players: Vec<Player> = v.get("players").items().iter().map(player_of).collect();
    let current = v.string("current").or_else(|| Current::default().pick(&players));
    Snapshot { available: v.get("available").as_bool().unwrap_or(true), players, current }
}

fn player_of(v: &Value) -> Player {
    let id = v.string("id").unwrap_or_default();
    let can = v.get("can");
    let flag = |key| can.get(key).as_bool().unwrap_or(true);
    Player {
        name: v.string("name").unwrap_or_else(|| id.clone()),
        id,
        app_id: v.string("app_id"),
        status: v.known("status", &["playing", "paused", "stopped"], "stopped"),
        title: v.string("title"),
        artist: v.string("artist"),
        album: v.string("album"),
        art_url: v.string("art_url"),
        length: v.get("length").as_f64(),
        volume: v.get("volume").as_f64(),
        shuffle: v.get("shuffle").as_bool(),
        repeat: v.string("repeat").map(|_| v.known("repeat", REPEATS, "none")),
        rate: v.get("rate").as_f64().unwrap_or(1.0),
        can: Can {
            play: flag("play"),
            pause: flag("pause"),
            next: flag("next"),
            previous: flag("previous"),
            seek: flag("seek"),
            raise: flag("raise"),
        },
        position: v
            .get("position")
            .as_f64()
            .map(|seconds| Position { seconds, at: Instant::now() }),
    }
}

const REPEATS: &[&str] = &["none", "track", "playlist"];

fn apply(s: &mut Snapshot, request: Request) {
    let (Request::Command(id, _)
    | Request::Volume(id, _)
    | Request::Shuffle(id, _)
    | Request::Repeat(id, _)
    | Request::Position(id, _)) = &request;
    let Some(player) = s.players.iter_mut().find(|p| &p.id == id) else { return };
    match request {
        Request::Command(_, command) => match command {
            Command::Play => player.status = "playing",
            Command::Pause => player.status = "paused",
            Command::PlayPause => {
                player.status = if player.status == "playing" { "paused" } else { "playing" };
            }
            Command::Stop => player.status = "stopped",
            Command::Next | Command::Previous | Command::Raise => {}
        },
        Request::Volume(_, v) => player.volume = Some(v),
        Request::Shuffle(_, on) => player.shuffle = Some(on),
        Request::Repeat(_, repeat) => player.repeat = Some(repeat),
        Request::Position(_, seconds) => {
            player.position = Some(Position { seconds, at: Instant::now() });
        }
    }
}
