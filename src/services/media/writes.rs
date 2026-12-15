// What a write to `svc.media` changes, the checked value to send, and the value it has now, for
// the setter to compare.
use std::time::Instant;

use super::values::position;
use crate::engine::{HostError, Value};
use crate::media::{Request, Snapshot};

const REPEATS: [&str; 3] = ["none", "track", "playlist"];

/// What a write changes: the current player's position, or one of a player's fields.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
pub(super) enum Key {
    Position,
    Volume(String),
    Shuffle(String),
    Repeat(String),
}

pub(super) fn key_of(list: Option<&str>, id: &Value, field: &str) -> Result<Key, HostError> {
    let unknown = || HostError::invalid(format!("media: {field} isn't writable"));
    if list.is_none() {
        return if field == "position" { Ok(Key::Position) } else { Err(unknown()) };
    }
    let player = id.as_str().map(str::to_owned).filter(|_| list == Some("players"));
    let player = player.ok_or_else(unknown)?;
    match field {
        "volume" => Ok(Key::Volume(player)),
        "shuffle" => Ok(Key::Shuffle(player)),
        "repeat" => Ok(Key::Repeat(player)),
        _ => Err(unknown()),
    }
}

// The value to send, or None when it's the wrong type. Levels are clamped and always floats, so
// they compare equal to the published ones.
pub(super) fn checked(key: &Key, value: &Value) -> Option<Value> {
    match key {
        Key::Position => value.as_f64().filter(|s| s.is_finite()).map(|s| s.max(0.0).into()),
        Key::Volume(_) => {
            value.as_f64().filter(|v| !v.is_nan()).map(|v| v.clamp(0.0, 100.0).into())
        }
        Key::Shuffle(_) => value.as_bool().map(Value::from),
        Key::Repeat(_) => value.as_str().filter(|r| REPEATS.contains(r)).map(Value::from),
    }
}

pub(super) fn expected(key: &Key) -> &'static str {
    match key {
        Key::Position => "seconds into the track",
        Key::Volume(_) => "a level from 0 to 100",
        Key::Shuffle(_) => "true or false",
        Key::Repeat(_) => "none, track or playlist",
    }
}

pub(super) fn current_value(s: &Snapshot, key: &Key, now: Instant) -> Value {
    let find = |id: &str| s.players.iter().find(|p| p.id == id);
    match key {
        Key::Position => position(s, now).into(),
        Key::Volume(id) => find(id).and_then(|p| p.volume).into(),
        Key::Shuffle(id) => find(id).and_then(|p| p.shuffle).map_or(Value::Null, Value::from),
        Key::Repeat(id) => find(id).and_then(|p| p.repeat).map_or(Value::Null, Value::from),
    }
}

// The request for a write the setter sends; `None` when the player or its track is gone by now.
pub(super) fn request_of(key: &Key, value: &Value, s: &Snapshot) -> Option<Request> {
    Some(match key {
        Key::Position => Request::Position(s.current.clone()?, value.as_f64()?),
        Key::Volume(id) => Request::Volume(id.clone(), value.as_f64()?),
        Key::Shuffle(id) => Request::Shuffle(id.clone(), value.as_bool()?),
        Key::Repeat(id) => {
            let repeat = REPEATS.iter().find(|r| Some(**r) == value.as_str())?;
            Request::Repeat(id.clone(), repeat)
        }
    })
}
