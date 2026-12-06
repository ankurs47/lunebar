// An audio backend for tests and `lunebar --test`: the test sets the snapshot and reads back what
// was followed and sent. Requests are applied to the snapshot, as a server would confirm them.
use std::cell::{Cell, RefCell};
use std::rc::Rc;

use super::{Backend, Device, Follow, Plugged, Port, Request, Snapshot, Stream, Target};
use crate::engine::Value;

#[derive(Default)]
pub struct Fake {
    snapshot: RefCell<Snapshot>,
    follow: Cell<Follow>,
    requests: RefCell<Vec<Request>>,
    on_change: RefCell<Option<Rc<dyn Fn()>>>,
}

impl Fake {
    /// Replaces the snapshot, as if the server sent it.
    pub fn set(&self, snapshot: Snapshot) {
        *self.snapshot.borrow_mut() = snapshot;
        self.changed();
    }

    pub fn following(&self) -> Follow {
        self.follow.get()
    }

    /// The requests sent since the last call, oldest first.
    pub fn take_requests(&self) -> Vec<Request> {
        self.requests.take()
    }

    fn changed(&self) {
        let on_change = self.on_change.borrow().clone();
        if let Some(f) = on_change {
            f();
        }
    }
}

impl Backend for Fake {
    fn listen(&self, on_change: Rc<dyn Fn()>) {
        *self.on_change.borrow_mut() = Some(on_change);
    }

    fn follow(&self, follow: Follow) {
        self.follow.set(follow);
    }

    fn snapshot(&self) -> Snapshot {
        self.snapshot.borrow().clone()
    }

    fn send(&self, request: Request, done: Box<dyn FnOnce(bool)>) {
        self.requests.borrow_mut().push(request.clone());
        apply(&mut self.snapshot.borrow_mut(), request);
        self.changed();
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
