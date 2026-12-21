// An MPRIS player's properties (`org.mpris.MediaPlayer2` and `.Player`) as a `Player`: the status
// and loop mode named, microseconds as seconds, volume as a percentage, and what players leave out
// or fill wrongly (an empty title, an artist that's a string, a zero length) as `None`.
use gtk::glib;

use super::{Can, Player};
use crate::platform::dbus::{Properties, Props};

const BUS_PREFIX: &str = "org.mpris.MediaPlayer2.";

/// The player on bus name `id` from its root and player interfaces' properties.
pub fn player(id: &str, root: impl Properties, player: impl Properties) -> Player {
    let metadata: Props = player.value("Metadata").unwrap_or_default();
    let flag = |name| player.value::<bool>(name).unwrap_or(false);
    Player {
        id: id.to_owned(),
        name: root.text("Identity").unwrap_or_else(|| short_name(id)),
        app_id: root.text("DesktopEntry"),
        status: status(player.value::<String>("PlaybackStatus").as_deref()),
        title: metadata.text("xesam:title"),
        artist: artists(&metadata),
        album: metadata.text("xesam:album"),
        art_url: metadata.text("mpris:artUrl"),
        length: metadata.get("mpris:length").and_then(seconds).filter(|s| *s > 0.0),
        volume: player
            .value::<f64>("Volume")
            .filter(|v| v.is_finite())
            .map(|v| (v.max(0.0) * 100.0).round()),
        shuffle: player.value("Shuffle"),
        repeat: player.value::<String>("LoopStatus").as_deref().and_then(repeat),
        rate: player.value::<f64>("Rate").filter(|r| r.is_finite() && *r > 0.0).unwrap_or(1.0),
        can: Can {
            play: flag("CanPlay"),
            pause: flag("CanPause"),
            next: flag("CanGoNext"),
            previous: flag("CanGoPrevious"),
            seek: flag("CanSeek"),
            raise: root.value::<bool>("CanRaise").unwrap_or(false),
        },
        position: None,
    }
}

/// `spotify` for `org.mpris.MediaPlayer2.spotify`, `vlc` for `...vlc.instance123`.
pub fn short_name(id: &str) -> String {
    let rest = id.strip_prefix(BUS_PREFIX).unwrap_or(id);
    let name = rest.split_once(".instance").map_or(rest, |(name, _)| name);
    name.to_owned()
}

/// The player's `Position` (microseconds) in seconds.
pub fn position(micros: &glib::Variant) -> Option<f64> {
    seconds(micros).filter(|s| *s >= 0.0)
}

fn status(name: Option<&str>) -> &'static str {
    match name {
        Some("Playing") => "playing",
        Some("Paused") => "paused",
        _ => "stopped",
    }
}

fn repeat(name: &str) -> Option<&'static str> {
    match name {
        "None" => Some("none"),
        "Track" => Some("track"),
        "Playlist" => Some("playlist"),
        _ => None,
    }
}

/// The `LoopStatus` MPRIS takes for a name `repeat` gives.
pub fn loop_status(repeat: &str) -> &'static str {
    match repeat {
        "track" => "Track",
        "playlist" => "Playlist",
        _ => "None",
    }
}

// Players send times as int64, and some as uint64 or a string of one.
fn seconds(v: &glib::Variant) -> Option<f64> {
    let micros = v
        .get::<i64>()
        .map(|n| n as f64)
        .or_else(|| v.get::<u64>().map(|n| n as f64))
        .or_else(|| v.get::<i32>().map(f64::from))
        .or_else(|| v.get::<u32>().map(f64::from))
        .or_else(|| v.get::<f64>())
        .or_else(|| v.get::<String>().and_then(|s| s.parse().ok()))?;
    Some(micros / 1e6).filter(|s| s.is_finite())
}

// `xesam:artist` is a list of strings, which a few players send as one.
fn artists(metadata: &Props) -> Option<String> {
    let artist = metadata.get("xesam:artist")?;
    let names = artist.get::<Vec<String>>().or_else(|| artist.get::<String>().map(|s| vec![s]))?;
    let names: Vec<String> = names.into_iter().filter(|n| !n.is_empty()).collect();
    (!names.is_empty()).then(|| names.join(", "))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::props;
    use glib::variant::ToVariant;

    fn metadata(entries: &[(&str, glib::Variant)]) -> glib::Variant {
        let dict = glib::VariantDict::new(None);
        for (key, value) in entries {
            dict.insert_value(key, value);
        }
        dict.end()
    }

    fn playing() -> Player {
        let meta = metadata(&[
            ("xesam:title", "Song".to_variant()),
            ("xesam:artist", vec!["A", "B"].to_variant()),
            ("xesam:album", "".to_variant()),
            ("mpris:length", 225_000_000i64.to_variant()),
            ("mpris:artUrl", "file:///tmp/art.png".to_variant()),
        ]);
        let root = props(&[("Identity", "Spotify".to_variant()), ("CanRaise", true.to_variant())]);
        let state = props(&[
            ("PlaybackStatus", "Playing".to_variant()),
            ("Metadata", meta),
            ("Volume", 0.504f64.to_variant()),
            ("LoopStatus", "Track".to_variant()),
            ("Shuffle", true.to_variant()),
            ("CanPlay", true.to_variant()),
            ("CanSeek", true.to_variant()),
        ]);
        player("org.mpris.MediaPlayer2.spotify", root, state)
    }

    #[test]
    fn metadata_and_controls_are_plain_values() {
        let p = playing();
        assert_eq!((p.status, p.name.as_str()), ("playing", "Spotify"));
        assert_eq!((p.title.as_deref(), p.artist.as_deref()), (Some("Song"), Some("A, B")));
        assert_eq!((p.album, p.length), (None, Some(225.0)));
        assert_eq!(p.art_url.as_deref(), Some("file:///tmp/art.png"));
        assert_eq!((p.volume, p.shuffle, p.repeat), (Some(50.0), Some(true), Some("track")));
        assert!(p.can.play && p.can.seek && p.can.raise && !p.can.next);
    }

    #[test]
    fn a_player_that_says_little_gets_neutral_values() {
        let p = player("org.mpris.MediaPlayer2.vlc.instance42", props(&[]), props(&[]));
        assert_eq!((p.name.as_str(), p.status, p.rate), ("vlc", "stopped", 1.0));
        assert_eq!(
            (p.title, p.length, p.volume, p.shuffle, p.repeat),
            (None, None, None, None, None)
        );
        assert_eq!(p.can, Can::default());
    }

    #[test]
    fn infinite_times_are_unknown_and_a_negative_volume_is_silence() {
        let meta = metadata(&[("mpris:length", "inf".to_variant())]);
        let state = props(&[("Metadata", meta), ("Volume", (-0.5f64).to_variant())]);
        let p = player("x", props(&[]), state);
        assert_eq!((p.length, p.volume), (None, Some(0.0)));
        assert_eq!(position(&f64::INFINITY.to_variant()), None);
    }

    #[test]
    fn odd_metadata_types_and_zero_lengths_are_handled() {
        let meta =
            metadata(&[("xesam:artist", "Solo".to_variant()), ("mpris:length", 0u64.to_variant())]);
        let p = player("x", props(&[]), props(&[("Metadata", meta)]));
        assert_eq!((p.artist.as_deref(), p.length), (Some("Solo"), None));
        assert_eq!(position(&(-5i64).to_variant()), None);
        assert_eq!(position(&3_500_000i64.to_variant()), Some(3.5));
    }
}
