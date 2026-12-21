// An audio backend for tests and `lunebar --test`: the test sets the snapshot and reads back what
// was followed and sent. Requests are applied to the snapshot, as a server would confirm them.
use super::{Backend, Device, Follow, Plugged, Port, Request, Snapshot, Stream, Target};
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

/// A snapshot from a test's plain object: `{ available, default_sink, default_source, sinks,
/// sources, streams, recordings }`, items with the service's field names.
pub fn snapshot_of(v: &Value) -> Snapshot {
    let devices = |key| v.get(key).items().iter().map(device_of).collect();
    let streams = |key| v.get(key).items().iter().map(stream_of).collect();
    Snapshot {
        available: v.get("available").as_bool().unwrap_or(true),
        default_sink: v.string("default_sink"),
        default_source: v.string("default_source"),
        sinks: devices("sinks"),
        sources: devices("sources"),
        streams: streams("streams"),
        recordings: streams("recordings"),
    }
}

fn device_of(v: &Value) -> Device {
    let port = |p: &Value| Port {
        id: p.string("id").unwrap_or_default(),
        name: p.string("name").unwrap_or_default(),
        available: p.get("available").as_bool().unwrap_or(true),
        kind: p.string("kind"),
    };
    let id = v.string("id").unwrap_or_default();
    let name = v.string("name").unwrap_or_else(|| id.clone());
    Device {
        short_name: v.string("short_name").unwrap_or_else(|| name.clone()),
        name,
        id,
        icon: v.string("icon"),
        form_factor: v.string("form_factor"),
        volume: v.get("volume").as_f64(),
        muted: v.get("muted").as_bool().unwrap_or(false),
        ports: v.get("ports").items().iter().map(port).collect(),
        port: v.string("port"),
        plugged: Plugged::Yes,
    }
}

fn stream_of(v: &Value) -> Stream {
    Stream {
        id: v.get("id").as_i64().and_then(|i| u32::try_from(i).ok()).unwrap_or(0),
        app: v.string("app"),
        app_id: v.string("app_id"),
        title: v.string("title"),
        volume: v.get("volume").as_f64(),
        muted: v.get("muted").as_bool().unwrap_or(false),
        device: v.string("device"),
    }
}

fn apply(s: &mut Snapshot, request: Request) {
    match request {
        Request::Volume(target, v) => {
            with_device(s, &target, |d| d.volume = Some(v));
            with_stream(s, &target, |st| st.volume = Some(v));
        }
        Request::Mute(target, m) => {
            with_device(s, &target, |d| d.muted = m);
            with_stream(s, &target, |st| st.muted = m);
        }
        Request::Port(target, port) => with_device(s, &target, |d| d.port = Some(port)),
        Request::MakeDefault(Target::Sink(id)) => s.default_sink = Some(id),
        Request::MakeDefault(Target::Source(id)) => s.default_source = Some(id),
        Request::MakeDefault(_) => {}
        Request::Move(target, device) => with_stream(s, &target, |st| st.device = Some(device)),
    }
}

fn with_device(s: &mut Snapshot, target: &Target, f: impl FnOnce(&mut Device)) {
    let (list, id) = match target {
        Target::Sink(id) => (&mut s.sinks, id),
        Target::Source(id) => (&mut s.sources, id),
        _ => return,
    };
    if let Some(d) = list.iter_mut().find(|d| &d.id == id) {
        f(d);
    }
}

fn with_stream(s: &mut Snapshot, target: &Target, f: impl FnOnce(&mut Stream)) {
    let (list, id) = match target {
        Target::Stream(id) => (&mut s.streams, id),
        Target::Recording(id) => (&mut s.recordings, id),
        _ => return,
    };
    if let Some(st) = list.iter_mut().find(|st| st.id == *id) {
        f(st);
    }
}
