// The media snapshot as `svc.media`'s field values, in the table's order.
use std::time::Instant;

use crate::engine::Value;
use crate::media::{Player, Snapshot};

// The fields' values in the table's order; `now` is when the position is counted to.
pub(super) fn values(s: &Snapshot, now: Instant) -> Vec<Value> {
    vec![
        s.available.into(),
        Value::Array(s.players.iter().map(player).collect()),
        Value::from(s.current.as_deref()),
        position(s, now).into(),
    ]
}

fn player(p: &Player) -> Value {
    let can = Value::object([
        ("play", p.can.play.into()),
        ("pause", p.can.pause.into()),
        ("next", p.can.next.into()),
        ("previous", p.can.previous.into()),
        ("seek", p.can.seek.into()),
        ("raise", p.can.raise.into()),
    ]);
    Value::object([
        ("id", p.id.as_str().into()),
        ("name", p.name.as_str().into()),
        ("app_id", Value::from(p.app_id.as_deref())),
        ("status", p.status.into()),
        ("title", Value::from(p.title.as_deref())),
        ("artist", Value::from(p.artist.as_deref())),
        ("album", Value::from(p.album.as_deref())),
        ("art_url", Value::from(p.art_url.as_deref())),
        ("length", p.length.into()),
        ("volume", p.volume.into()),
        ("shuffle", p.shuffle.into()),
        ("repeat", Value::from(p.repeat)),
        ("rate", p.rate.into()),
        ("can", can),
    ])
}

/// The current player's position in seconds, to a tenth: where it was read, plus the time since at
/// the player's rate while it plays, never past its end. `None` while it isn't read.
pub(super) fn position(s: &Snapshot, now: Instant) -> Option<f64> {
    let player = s.players.iter().find(|p| Some(&p.id) == s.current.as_ref())?;
    let read = player.position?;
    let elapsed = now.saturating_duration_since(read.at).as_secs_f64();
    let moved = if player.status == "playing" { elapsed * player.rate } else { 0.0 };
    let seconds = read.seconds + moved;
    let seconds = player.length.map_or(seconds, |length| seconds.min(length));
    Some((seconds * 10.0).round() / 10.0)
}

#[cfg(test)]
mod tests {
    use std::time::Duration;

    use super::*;
    use crate::media::Position;

    fn snapshot(status: &'static str, rate: f64, at: Instant) -> Snapshot {
        let player = Player {
            id: "a".into(),
            status,
            rate,
            length: Some(100.0),
            position: Some(Position { seconds: 10.0, at }),
            ..Player::default()
        };
        Snapshot { available: true, players: vec![player], current: Some("a".into()) }
    }

    #[test]
    fn a_playing_position_counts_on_at_the_rate_and_stops_at_the_end() {
        let at = Instant::now();
        let later = |s| at + Duration::from_secs(s);
        assert_eq!(position(&snapshot("playing", 1.0, at), later(5)), Some(15.0));
        assert_eq!(position(&snapshot("playing", 2.0, at), later(5)), Some(20.0));
        assert_eq!(position(&snapshot("playing", 1.0, at), later(500)), Some(100.0));
    }

    #[test]
    fn a_paused_position_holds_and_an_unread_one_is_null() {
        let at = Instant::now();
        let later = at + Duration::from_secs(5);
        assert_eq!(position(&snapshot("paused", 1.0, at), later), Some(10.0));
        assert_eq!(position(&snapshot("stopped", 1.0, at), later), Some(10.0));
        let mut unread = snapshot("playing", 1.0, at);
        unread.players[0].position = None;
        assert_eq!(position(&unread, later), None);
        assert_eq!(position(&Snapshot::default(), later), None);
    }
}
