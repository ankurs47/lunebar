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
    /// The player that was current when it was written, so a seek in flight doesn't stand in for
    /// one on the player that is current after it.
    Position(String),
    Volume(String),
    Shuffle(String),
    Repeat(String),
}

/// The key for a write to `field`; `current` is the current player's id, if any.
pub(super) fn key_of(
    list: Option<&str>,
    id: &Value,
    field: &str,
    current: Result<String, HostError>,
) -> Result<Key, HostError> {
    let unknown = || HostError::invalid(format!("media: {field} isn't writable"));
    if list.is_none() {
        return if field == "position" { current.map(Key::Position) } else { Err(unknown()) };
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
        Key::Position(_) => value.as_f64().filter(|s| s.is_finite()).map(|s| s.max(0.0).into()),
        Key::Volume(_) => {
            value.as_f64().filter(|v| !v.is_nan()).map(|v| v.clamp(0.0, 100.0).into())
        }
        Key::Shuffle(_) => value.as_bool().map(Value::from),
        Key::Repeat(_) => value.as_str().filter(|r| REPEATS.contains(r)).map(Value::from),
    }
}

pub(super) fn expected(key: &Key) -> &'static str {
    match key {
        Key::Position(_) => "seconds into the track",
        Key::Volume(_) => "a level from 0 to 100",
        Key::Shuffle(_) => "true or false",
        Key::Repeat(_) => "none, track or playlist",
    }
}

pub(super) fn current_value(s: &Snapshot, key: &Key, now: Instant) -> Value {
    let find = |id: &str| s.players.iter().find(|p| p.id == id);
    match key {
        // Another player's position isn't counted, so a seek for it is never taken as done.
        Key::Position(id) if Some(id) == s.current.as_ref() => position(s, now).into(),
        Key::Position(_) => Value::Null,
        Key::Volume(id) => find(id).and_then(|p| p.volume).into(),
        Key::Shuffle(id) => find(id).and_then(|p| p.shuffle).map_or(Value::Null, Value::from),
        Key::Repeat(id) => find(id).and_then(|p| p.repeat).map_or(Value::Null, Value::from),
    }
}

// The request for a write the setter sends; `None` when the player or its track is gone by now.
pub(super) fn request_of(key: &Key, value: &Value, s: &Snapshot) -> Option<Request> {
    Some(match key {
        Key::Position(id) => {
            // A seek for a player that's no longer there isn't sent to another.
            s.players.iter().any(|p| &p.id == id).then_some(())?;
            Request::Position(id.clone(), value.as_f64()?)
        }
        Key::Volume(id) => Request::Volume(id.clone(), value.as_f64()?),
        Key::Shuffle(id) => Request::Shuffle(id.clone(), value.as_bool()?),
        Key::Repeat(id) => {
            let repeat = REPEATS.iter().find(|r| Some(**r) == value.as_str())?;
            Request::Repeat(id.clone(), repeat)
        }
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::media::Player;

    fn snapshot(current: &str) -> Snapshot {
        let player = |id: &str| Player { id: id.into(), ..Player::default() };
        Snapshot {
            available: true,
            players: vec![player("a"), player("b")],
            current: Some(current.into()),
        }
    }

    #[test]
    fn a_seek_keeps_its_player_and_is_dropped_when_that_player_is_gone() {
        let key = Key::Position("a".into());
        let request = request_of(&key, &10.0.into(), &snapshot("b"));
        assert_eq!(request, Some(Request::Position("a".into(), 10.0)));
        let gone = Snapshot { players: vec![], ..snapshot("b") };
        assert_eq!(request_of(&key, &10.0.into(), &gone), None);
    }

    #[test]
    fn another_players_position_is_not_the_current_value() {
        let key = Key::Position("a".into());
        assert_eq!(current_value(&snapshot("b"), &key, Instant::now()), Value::Null);
    }
}
