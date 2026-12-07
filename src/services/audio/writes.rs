// What a write to `svc.audio` changes: its target and part, the checked value to send, and the
// value it has now, for the setter to compare.
use crate::audio::{Device, Snapshot, Stream, Target};
use crate::engine::{HostError, Value};

use super::values::optional;

/// What a write changes on its target.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub(super) enum Part {
    Volume,
    Muted,
    Port,
}

// What a write to `field` of the item `id` in `list` (or of the service itself) changes.
pub(super) fn write_target(
    s: &Snapshot,
    list: Option<&str>,
    id: &Value,
    field: &str,
) -> Result<(Target, Part), HostError> {
    let unknown = || HostError::invalid(format!("audio: {field} isn't writable"));
    let default = |device: &Option<String>, what: &str| {
        device.clone().ok_or_else(|| HostError::invalid(format!("audio: no default {what}")))
    };
    let device_id = || id.as_str().map(str::to_owned).ok_or_else(unknown);
    let target = match list {
        None if field.starts_with("mic_") => Target::Source(default(&s.default_source, "source")?),
        None => Target::Sink(default(&s.default_sink, "sink")?),
        Some("sinks") => Target::Sink(device_id()?),
        Some("sources") => Target::Source(device_id()?),
        Some(list @ ("streams" | "recordings")) => {
            stream_target(list == "streams", Some(id), field)?
        }
        Some(_) => return Err(unknown()),
    };
    let part = match field.trim_start_matches("mic_") {
        "volume" => Part::Volume,
        "muted" => Part::Muted,
        "port" if list.is_some() && matches!(target, Target::Sink(_) | Target::Source(_)) => {
            Part::Port
        }
        _ => return Err(unknown()),
    };
    Ok((target, part))
}

pub(super) fn stream_target(
    playback: bool,
    id: Option<&Value>,
    what: &str,
) -> Result<Target, HostError> {
    let index = id.and_then(Value::as_i64).and_then(|i| u32::try_from(i).ok());
    let index = index.ok_or_else(|| HostError::invalid(format!("audio: {what}: a stream id")))?;
    Ok(if playback { Target::Stream(index) } else { Target::Recording(index) })
}

// The value to send, or None when it's the wrong type. Levels are clamped and always floats, so
// they compare equal to the published ones.
pub(super) fn checked(part: Part, value: &Value, max_volume: f64) -> Option<Value> {
    match part {
        Part::Volume => {
            value.as_f64().filter(|v| !v.is_nan()).map(|v| v.clamp(0.0, max_volume).into())
        }
        Part::Muted => value.as_bool().map(Value::from),
        Part::Port => value.as_str().map(Value::from),
    }
}

pub(super) fn expected(part: Part) -> &'static str {
    match part {
        Part::Volume => "a level from 0 to 100",
        Part::Muted => "true or false",
        Part::Port => "a port id",
    }
}

pub(super) fn current(s: &Snapshot, target: &Target, part: Part) -> Value {
    let device = |list: &[Device], id: &str| list.iter().find(|d| d.id == id).cloned();
    let stream = |list: &[Stream], id: u32| list.iter().find(|st| st.id == id).cloned();
    let (volume, muted, port) = match target {
        Target::Sink(id) => from_device(device(&s.sinks, id)),
        Target::Source(id) => from_device(device(&s.sources, id)),
        Target::Stream(id) => from_stream(stream(&s.streams, *id)),
        Target::Recording(id) => from_stream(stream(&s.recordings, *id)),
    };
    match part {
        Part::Volume => volume,
        Part::Muted => muted,
        Part::Port => port,
    }
}

fn from_device(d: Option<Device>) -> (Value, Value, Value) {
    d.map_or((Value::Null, Value::Null, Value::Null), |d| {
        (d.volume.into(), d.muted.into(), optional(d.port.as_deref()))
    })
}

fn from_stream(st: Option<Stream>) -> (Value, Value, Value) {
    st.map_or((Value::Null, Value::Null, Value::Null), |st| {
        (st.volume.into(), st.muted.into(), Value::Null)
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn snapshot() -> Snapshot {
        let port = Device { id: "speakers".into(), port: Some("jack".into()), ..Device::default() };
        Snapshot {
            default_sink: Some("speakers".into()),
            sinks: vec![port],
            recordings: vec![Stream { id: 3, volume: 20.0, ..Stream::default() }],
            ..Snapshot::default()
        }
    }

    #[test]
    fn targets_follow_the_list_and_the_defaults() {
        let s = snapshot();
        let sink = Target::Sink("speakers".into());
        assert_eq!(write_target(&s, None, &Value::Null, "volume").ok(), Some((sink, Part::Volume)));
        assert!(write_target(&s, None, &Value::Null, "mic_volume").is_err(), "no default source");
        assert_eq!(
            write_target(&s, Some("recordings"), &3u32.into(), "muted").ok(),
            Some((Target::Recording(3), Part::Muted))
        );
        assert!(write_target(&s, Some("recordings"), &(-1i64).into(), "muted").is_err());
    }

    #[test]
    fn the_current_value_is_read_from_the_snapshot() {
        let s = snapshot();
        let sink = Target::Sink("speakers".into());
        assert_eq!(current(&s, &sink, Part::Port), Value::from("jack"));
        assert_eq!(current(&s, &Target::Recording(3), Part::Volume), Value::from(20.0));
        assert_eq!(current(&s, &Target::Stream(9), Part::Muted), Value::Null);
    }

    #[test]
    fn levels_are_clamped_floats() {
        assert_eq!(checked(Part::Volume, &(-5i64).into(), 100.0), Some(Value::from(0.0)));
        assert_eq!(checked(Part::Volume, &f64::NAN.into(), 100.0), None);
        assert_eq!(checked(Part::Muted, &"yes".into(), 100.0), None);
    }
}
