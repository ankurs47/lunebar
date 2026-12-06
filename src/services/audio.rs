// `svc.audio` (services.md): the audio backend's snapshot as fields, its levels, mutes and ports as
// writable fields through a coalescing setter, and default devices and stream moves as methods.
// The `devices` feed keeps the backend connected; `streams` adds the apps' streams. Pulse has no
// bus name to watch, so `available` belongs to `devices` too.
use std::cell::{Cell, RefCell};
use std::rc::{Rc, Weak};

use super::Service;
use super::feeds::Feeds;
use super::published::Published;
use super::setter::Setter;
use super::table::{Field, ItemField, ItemMethod, Kind, Table};
use crate::audio::{Backend, Device, Follow, Request, Snapshot, Stream, Target};
use crate::engine::{HostError, Value};

static TABLE: Table = Table {
    fields: &[
        Field::new("available", Kind::Value).feed("devices"),
        Field::new("sinks", Kind::List).feed("devices"),
        Field::new("sources", Kind::List).feed("devices"),
        Field::new("sink", Kind::Item("sinks")).feed("devices"),
        Field::new("source", Kind::Item("sources")).feed("devices"),
        Field::new("volume", Kind::Value).feed("devices").writable(),
        Field::new("muted", Kind::Value).feed("devices").writable(),
        Field::new("mic_volume", Kind::Value).feed("devices").writable(),
        Field::new("mic_muted", Kind::Value).feed("devices").writable(),
        Field::new("streams", Kind::List).feed("streams"),
        Field::new("recordings", Kind::List).feed("streams"),
        // `services.audio.max_volume`, for sliders and scrolling.
        Field::new("max_volume", Kind::Value),
    ],
    methods: &[],
    item_methods: &[
        ItemMethod { list: "sinks", name: "make_default", method: "make_default_sink" },
        ItemMethod { list: "sources", name: "make_default", method: "make_default_source" },
        ItemMethod { list: "streams", name: "move_to", method: "move_stream" },
        ItemMethod { list: "recordings", name: "move_to", method: "move_recording" },
    ],
    item_writes: &[
        ItemField { list: "sinks", name: "volume" },
        ItemField { list: "sinks", name: "muted" },
        ItemField { list: "sinks", name: "port" },
        ItemField { list: "sources", name: "volume" },
        ItemField { list: "sources", name: "muted" },
        ItemField { list: "sources", name: "port" },
        ItemField { list: "streams", name: "volume" },
        ItemField { list: "streams", name: "muted" },
        ItemField { list: "recordings", name: "volume" },
        ItemField { list: "recordings", name: "muted" },
    ],
    async_methods: &[],
    async_item_methods: &[],
};

const DEFAULT_MAX_VOLUME: f64 = 100.0;

/// What a write changes on its target.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
enum Part {
    Volume,
    Muted,
    Port,
}

type Key = (Target, Part);

pub struct AudioService {
    backend: RefCell<Rc<dyn Backend>>,
    published: Rc<Published>,
    feeds: Rc<Feeds>,
    setter: Rc<Setter<Key>>,
    max_volume: Cell<f64>,
}

impl AudioService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        let service = Rc::new_cyclic(|weak: &Weak<Self>| Self {
            published: Published::new(&TABLE, values(&Snapshot::default(), DEFAULT_MAX_VOLUME)),
            feeds: Feeds::new(TABLE.feeds()),
            setter: Setter::new(sender(weak.clone())),
            backend: RefCell::new(backend.clone()),
            max_volume: Cell::new(DEFAULT_MAX_VOLUME),
        });
        let weak = Rc::downgrade(&service);
        service.feeds.listen(move |_, _| {
            if let Some(s) = weak.upgrade() {
                s.follow();
            }
        });
        service.use_backend(backend);
        service
    }

    /// Swaps the backend: tests fake the server with it.
    pub fn use_backend(self: &Rc<Self>, backend: Rc<dyn Backend>) {
        let weak = Rc::downgrade(self);
        backend.listen(Rc::new(move || {
            if let Some(s) = weak.upgrade() {
                s.republish();
            }
        }));
        let old = self.backend.replace(backend);
        old.follow(Follow::default());
        self.follow();
        self.republish();
    }

    fn backend(&self) -> Rc<dyn Backend> {
        self.backend.borrow().clone()
    }

    fn follow(&self) {
        let devices = self.feeds.running("devices");
        let streams = self.feeds.running("streams");
        self.backend().follow(Follow { devices, streams });
    }

    fn republish(&self) {
        self.published.publish(values(&self.backend().snapshot(), self.max_volume.get()));
    }

    fn send(&self, request: Request, feed: &str) {
        self.feeds.touch(feed);
        self.backend().send(request, Box::new(log_failure));
    }
}

impl Service for AudioService {
    fn published(&self) -> &Rc<Published> {
        &self.published
    }

    fn call(&self, method: &str, args: &[Value]) -> Result<Value, HostError> {
        let id = |i: usize| -> Result<&str, HostError> {
            args.get(i).and_then(Value::as_str).ok_or_else(|| {
                HostError::invalid(format!("audio: {method}: argument {} must be an id", i + 1))
            })
        };
        let (request, feed) = match method {
            "make_default_sink" => (Request::MakeDefault(Target::Sink(id(0)?.into())), "devices"),
            "make_default_source" => {
                (Request::MakeDefault(Target::Source(id(0)?.into())), "devices")
            }
            "move_stream" | "move_recording" => {
                let target = stream_target(method == "move_stream", args.first(), method)?;
                (Request::Move(target, id(1)?.into()), "streams")
            }
            _ => return Err(HostError::invalid(format!("audio: no method '{method}'"))),
        };
        self.send(request, feed);
        Ok(Value::Null)
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(&self.feeds)
    }

    fn write(
        &self,
        list: Option<&str>,
        id: &Value,
        field: &str,
        value: &Value,
    ) -> Result<(), HostError> {
        let snapshot = self.backend().snapshot();
        let (target, part) = write_target(&snapshot, list, id, field)?;
        let value = checked(part, value, self.max_volume.get())
            .ok_or_else(|| HostError::invalid(format!("audio: {field}: {}", expected(part))))?;
        let feed = match target {
            Target::Sink(_) | Target::Source(_) => "devices",
            Target::Stream(_) | Target::Recording(_) => "streams",
        };
        self.feeds.touch(feed);
        let current = current(&snapshot, &target, part);
        self.setter.write((target, part), value, &current);
        Ok(())
    }

    fn option_names(&self) -> &'static [&'static str] {
        &["max_volume"]
    }

    fn set_option(&self, name: &str, value: &Value) -> Result<(), String> {
        match (name, value.as_f64()) {
            ("max_volume", Some(v)) if v.is_finite() && v >= 0.0 => {
                self.max_volume.set(v);
                self.republish();
                Ok(())
            }
            _ => Err("a percentage, such as 150".into()),
        }
    }
}

// The setter's sender: each coalesced write becomes one request to the current backend.
fn sender(weak: Weak<AudioService>) -> impl Fn(&Key, &Value, super::setter::Done) {
    move |(target, part), value, done| {
        let Some(service) = weak.upgrade() else { return done() };
        let request = match part {
            Part::Volume => Request::Volume(target.clone(), value.as_f64().unwrap_or(0.0)),
            Part::Muted => Request::Mute(target.clone(), value.as_bool().unwrap_or(false)),
            Part::Port => Request::Port(target.clone(), value.as_str().unwrap_or("").into()),
        };
        service.backend().send(
            request,
            Box::new(move |ok| {
                log_failure(ok);
                done();
            }),
        );
    }
}

fn log_failure(ok: bool) {
    if !ok {
        log::warn!(target: "audio", "the audio server refused a change");
    }
}

// What a write to `field` of the item `id` in `list` (or of the service itself) changes.
fn write_target(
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

fn stream_target(playback: bool, id: Option<&Value>, what: &str) -> Result<Target, HostError> {
    let index = id.and_then(Value::as_i64).and_then(|i| u32::try_from(i).ok());
    let index = index.ok_or_else(|| HostError::invalid(format!("audio: {what}: a stream id")))?;
    Ok(if playback { Target::Stream(index) } else { Target::Recording(index) })
}

// The value to send, or None when it's the wrong type. Levels are clamped and always floats, so
// they compare equal to the published ones.
fn checked(part: Part, value: &Value, max_volume: f64) -> Option<Value> {
    match part {
        Part::Volume => {
            value.as_f64().filter(|v| !v.is_nan()).map(|v| v.clamp(0.0, max_volume).into())
        }
        Part::Muted => value.as_bool().map(Value::from),
        Part::Port => value.as_str().map(Value::from),
    }
}

fn expected(part: Part) -> &'static str {
    match part {
        Part::Volume => "a level from 0 to 100",
        Part::Muted => "true or false",
        Part::Port => "a port id",
    }
}

fn current(s: &Snapshot, target: &Target, part: Part) -> Value {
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

// The fields' values in the table's order.
fn values(s: &Snapshot, max_volume: f64) -> Vec<Value> {
    let find = |list: &[Device], id: &Option<String>| {
        id.as_ref().and_then(|id| list.iter().find(|d| &d.id == id)).cloned()
    };
    let (sink, source) = (find(&s.sinks, &s.default_sink), find(&s.sources, &s.default_source));
    let level = |d: &Option<Device>| d.as_ref().map_or(f64::NAN, |d| d.volume);
    let muted = |d: &Option<Device>| d.as_ref().is_some_and(|d| d.muted);
    let id = |d: &Option<Device>| optional(d.as_ref().map(|d| d.id.as_str()));
    let devices = |list: &[Device], default: &Option<Device>| {
        let is_default = |d: &Device| default.as_ref().is_some_and(|x| x.id == d.id);
        Value::Array(list.iter().map(|d| device(d, is_default(d))).collect())
    };
    vec![
        s.available.into(),
        devices(&s.sinks, &sink),
        devices(&s.sources, &source),
        id(&sink),
        id(&source),
        level(&sink).into(),
        muted(&sink).into(),
        level(&source).into(),
        muted(&source).into(),
        Value::Array(s.streams.iter().map(stream).collect()),
        Value::Array(s.recordings.iter().map(stream).collect()),
        max_volume.into(),
    ]
}

fn device(d: &Device, default: bool) -> Value {
    let port = |p: &crate::audio::Port| {
        Value::object([
            ("id", p.id.as_str().into()),
            ("name", p.name.as_str().into()),
            ("available", p.available.into()),
        ])
    };
    Value::object([
        ("id", d.id.as_str().into()),
        ("name", d.name.as_str().into()),
        ("short_name", d.short_name.as_str().into()),
        ("icon", optional(d.icon.as_deref())),
        ("volume", d.volume.into()),
        ("muted", d.muted.into()),
        ("default", default.into()),
        ("ports", Value::Array(d.ports.iter().map(port).collect())),
        ("port", optional(d.port.as_deref())),
    ])
}

fn stream(st: &Stream) -> Value {
    Value::object([
        ("id", st.id.into()),
        ("app", optional(st.app.as_deref())),
        ("app_id", optional(st.app_id.as_deref())),
        ("title", optional(st.title.as_deref())),
        ("volume", st.volume.into()),
        ("muted", st.muted.into()),
        ("device", optional(st.device.as_deref())),
    ])
}

fn optional(s: Option<&str>) -> Value {
    s.map_or(Value::Null, Value::from)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::audio::fake::Fake;
    use crate::testing::on_main_context;

    fn dev(id: &str, volume: f64) -> Device {
        Device { id: id.into(), name: id.to_uppercase(), volume, ..Device::default() }
    }

    fn snapshot() -> Snapshot {
        Snapshot {
            available: true,
            default_sink: Some("speakers".into()),
            default_source: Some("mic".into()),
            sinks: vec![dev("headphones", 30.0), dev("speakers", 40.0)],
            sources: vec![dev("mic", 70.0)],
            streams: vec![Stream { id: 5, volume: 80.0, ..Stream::default() }],
            recordings: vec![],
        }
    }

    fn faked() -> (Rc<AudioService>, Rc<Fake>) {
        let fake = Rc::new(Fake::default());
        fake.set(snapshot());
        let service = AudioService::new(fake.clone());
        service.feeds.set_linger(std::time::Duration::ZERO);
        (service, fake)
    }

    #[test]
    fn the_defaults_and_their_levels_are_published() {
        let (service, _) = faked();
        let values = service.published.values();
        assert_eq!(*values.get("sink"), Value::from("speakers"));
        assert_eq!(*values.get("volume"), Value::from(40.0));
        assert_eq!(*values.get("mic_volume"), Value::from(70.0));
        let Value::Array(sinks) = values.get("sinks") else { panic!("sinks") };
        assert_eq!(*sinks[1].get("default"), Value::from(true));
        assert_eq!(*sinks[0].get("default"), Value::from(false));
    }

    #[test]
    fn the_backend_follows_the_feeds() {
        let (service, fake) = faked();
        assert_eq!(fake.following(), Follow::default());
        let devices = service.feeds.acquire("devices");
        assert_eq!(fake.following(), Follow { devices: true, streams: false });
        let streams = service.feeds.acquire("streams");
        assert!(fake.following().streams);
        drop((devices, streams));
        assert_eq!(fake.following(), Follow::default());
    }

    #[test]
    fn writes_are_clamped_floats_and_reach_the_right_target() {
        on_main_context(writes_reach_their_targets);
    }

    fn writes_reach_their_targets() {
        let (service, fake) = faked();
        let _devices = service.feeds.acquire("devices");
        service.write(None, &Value::Null, "volume", &Value::from(500i64)).expect("a write");
        service.write(None, &Value::Null, "mic_muted", &true.into()).expect("a write");
        service.write(Some("streams"), &5u32.into(), "volume", &50i64.into()).expect("a write");
        assert_eq!(
            fake.take_requests(),
            [
                Request::Volume(Target::Sink("speakers".into()), 100.0),
                Request::Mute(Target::Source("mic".into()), true),
                Request::Volume(Target::Stream(5), 50.0),
            ]
        );
        assert_eq!(*service.published.values().get("volume"), Value::from(100.0));
    }

    #[test]
    fn a_write_equal_to_the_level_sends_nothing_and_bad_writes_are_refused() {
        on_main_context(equal_and_bad_writes);
    }

    fn equal_and_bad_writes() {
        let (service, fake) = faked();
        service.write(None, &Value::Null, "volume", &40i64.into()).expect("a write");
        assert!(fake.take_requests().is_empty(), "40 is the level already");
        assert!(service.write(None, &Value::Null, "volume", &"loud".into()).is_err());
        assert!(service.write(Some("streams"), &5u32.into(), "port", &"x".into()).is_err());
        assert!(service.write(Some("nope"), &Value::Null, "volume", &1i64.into()).is_err());
        assert!(service.write(None, &Value::Null, "port", &"x".into()).is_err());
    }

    #[test]
    fn max_volume_raises_the_clamp() {
        on_main_context(raised_clamp);
    }

    fn raised_clamp() {
        let (service, fake) = faked();
        service.set_option("max_volume", &150i64.into()).expect("an option");
        service.write(None, &Value::Null, "volume", &140i64.into()).expect("a write");
        assert_eq!(fake.take_requests(), [Request::Volume(Target::Sink("speakers".into()), 140.0)]);
        assert_eq!(*service.published.values().get("max_volume"), Value::from(150.0));
        assert!(service.set_option("max_volume", &"x".into()).is_err());
    }

    #[test]
    fn methods_make_defaults_and_move_streams() {
        on_main_context(defaults_and_moves);
    }

    fn defaults_and_moves() {
        let (service, fake) = faked();
        service.call("make_default_sink", &["headphones".into()]).expect("a call");
        service.call("move_stream", &[5u32.into(), "headphones".into()]).expect("a call");
        assert!(service.call("move_stream", &["x".into(), "y".into()]).is_err());
        assert!(service.call("nope", &[]).is_err());
        assert_eq!(
            fake.take_requests(),
            [
                Request::MakeDefault(Target::Sink("headphones".into())),
                Request::Move(Target::Stream(5), "headphones".into()),
            ]
        );
        assert_eq!(*service.published.values().get("sink"), Value::from("headphones"));
    }
}
