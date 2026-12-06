// What the Pulse backend has heard, by the server's indexes, and the snapshot made from it: streams
// name their device by index, which becomes the device's name here, and recordings from monitor
// sources (level meters, visualisers) are left out.
use std::collections::{BTreeMap, BTreeSet};

use super::{Device, Snapshot, Stream};

/// A stream and the index of the sink or source it's on.
pub type Placed = (Stream, u32);

#[derive(Debug, Default)]
pub struct Tables {
    pub default_sink: Option<String>,
    pub default_source: Option<String>,
    pub sinks: BTreeMap<u32, Device>,
    /// Sources that aren't monitors.
    pub sources: BTreeMap<u32, Device>,
    pub monitors: BTreeSet<u32>,
    pub streams: BTreeMap<u32, Placed>,
    pub recordings: BTreeMap<u32, Placed>,
}

impl Tables {
    pub fn snapshot(&self, available: bool) -> Snapshot {
        let placed = |devices: &BTreeMap<u32, Device>, (stream, at): &Placed| Stream {
            device: devices.get(at).map(|d| d.id.clone()),
            ..stream.clone()
        };
        Snapshot {
            available,
            default_sink: self.default_sink.clone(),
            default_source: self.default_source.clone(),
            sinks: by_name(&self.sinks),
            sources: by_name(&self.sources),
            streams: self.streams.values().map(|s| placed(&self.sinks, s)).collect(),
            recordings: self
                .recordings
                .values()
                .filter(|(_, at)| !self.monitors.contains(at))
                .map(|s| placed(&self.sources, s))
                .collect(),
        }
    }
}

fn by_name(devices: &BTreeMap<u32, Device>) -> Vec<Device> {
    let mut list: Vec<Device> = devices.values().cloned().collect();
    list.sort_by(|a, b| a.name.cmp(&b.name).then_with(|| a.id.cmp(&b.id)));
    list
}

#[cfg(test)]
mod tests {
    use super::*;

    fn device(id: &str) -> Device {
        named(id, "")
    }

    fn named(id: &str, name: &str) -> Device {
        Device { id: id.into(), name: name.into(), ..Device::default() }
    }

    fn stream(id: u32) -> Stream {
        Stream { id, ..Stream::default() }
    }

    #[test]
    fn streams_name_their_device_and_monitor_recordings_are_left_out() {
        let mut tables = Tables::default();
        tables.sinks.insert(4, device("speakers"));
        tables.sources.insert(7, device("mic"));
        tables.monitors.insert(5);
        tables.streams.insert(30, (stream(30), 4));
        tables.streams.insert(31, (stream(31), 99));
        tables.recordings.insert(40, (stream(40), 7));
        tables.recordings.insert(41, (stream(41), 5));
        let snapshot = tables.snapshot(true);
        assert_eq!(snapshot.streams[0].device.as_deref(), Some("speakers"));
        assert_eq!(snapshot.streams[1].device, None, "a sink not heard of yet");
        assert_eq!(snapshot.recordings.len(), 1);
        assert_eq!(snapshot.recordings[0].device.as_deref(), Some("mic"));
    }

    #[test]
    fn devices_are_ordered_by_name_then_id() {
        let mut tables = Tables::default();
        tables.sinks.insert(1, named("a", "Speakers"));
        tables.sinks.insert(2, named("c", "HDMI"));
        tables.sinks.insert(3, named("b", "HDMI"));
        let ids: Vec<String> = tables.snapshot(true).sinks.into_iter().map(|d| d.id).collect();
        assert_eq!(ids, ["b", "c", "a"]);
    }
}
