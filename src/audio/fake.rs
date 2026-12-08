// An audio backend for tests and `lunebar --test`: the test sets the snapshot and reads back what
// was followed and sent. Requests are applied to the snapshot, as a server would confirm them.
use super::{Backend, Device, Follow, Plugged, Port, Request, Snapshot, Stream, Target};
use crate::engine::Value;
use crate::source::FakeSource;

pub type Fake = FakeSource<Snapshot, Follow, Request>;

impl Backend for Fake {
    fn send(&self, request: Request, done: Box<dyn FnOnce(bool)>) {
        self.record(request.clone());
        self.update(|s| apply(s, request));
        done(true);
    }
}

/// A snapshot from a test's plain object: `{ available, default_sink, default_source, sinks,
/// sources, streams, recordings }`, items with the service's field names.
pub fn snapshot_of(v: &Value) -> Snapshot {
    let devices = |key| list(v.get(key)).iter().map(device_of).collect();
    let streams = |key| list(v.get(key)).iter().map(stream_of).collect();
    Snapshot {
        available: v.get("available").as_bool().unwrap_or(true),
        default_sink: string(v, "default_sink"),
        default_source: string(v, "default_source"),
        sinks: devices("sinks"),
        sources: devices("sources"),
        streams: streams("streams"),
        recordings: streams("recordings"),
    }
}

fn device_of(v: &Value) -> Device {
    let port = |p: &Value| Port {
        id: string(p, "id").unwrap_or_default(),
        name: string(p, "name").unwrap_or_default(),
        available: p.get("available").as_bool().unwrap_or(true),
    };
    let id = string(v, "id").unwrap_or_default();
    let name = string(v, "name").unwrap_or_else(|| id.clone());
    Device {
        short_name: string(v, "short_name").unwrap_or_else(|| name.clone()),
        name,
        id,
        icon: string(v, "icon"),
        volume: v.get("volume").as_f64().unwrap_or(f64::NAN),
        muted: v.get("muted").as_bool().unwrap_or(false),
        ports: list(v.get("ports")).iter().map(port).collect(),
        port: string(v, "port"),
        plugged: Plugged::Yes,
    }
}

fn stream_of(v: &Value) -> Stream {
    Stream {
        id: v.get("id").as_i64().and_then(|i| u32::try_from(i).ok()).unwrap_or(0),
        app: string(v, "app"),
        app_id: string(v, "app_id"),
        title: string(v, "title"),
        volume: v.get("volume").as_f64().unwrap_or(f64::NAN),
        muted: v.get("muted").as_bool().unwrap_or(false),
        device: string(v, "device"),
    }
}

fn list(v: &Value) -> &[Value] {
    match v {
        Value::Array(items) => items,
        _ => &[],
    }
}

fn string(v: &Value, key: &str) -> Option<String> {
    v.get(key).as_str().map(str::to_owned)
}

fn apply(s: &mut Snapshot, request: Request) {
    match request {
        Request::Volume(target, v) => {
            with_device(s, &target, |d| d.volume = v);
            with_stream(s, &target, |st| st.volume = v);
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
