// `svc.audio` (services.md): the audio backend's snapshot as fields, its levels, mutes and ports as
// writable fields through a coalescing setter, and default devices and stream moves as methods.
// The `devices` feed keeps the backend connected; `streams` adds the apps' streams. Pulse has no
// bus name to watch, so `available` belongs to `devices` too.
mod values;
mod writes;

use std::cell::Cell;
use std::rc::{Rc, Weak};

use super::backed::Backed;
use super::feeds::Feeds;
use super::published::Published;
use super::setter::Setter;
use super::table::{Field, ItemField, ItemMethod, Kind, Table};
use super::{Service, id_arg};
use crate::audio::{Backend, Follow, Request, Target};
use crate::engine::{HostError, Value};
use values::values;
use writes::{Part, checked, current, expected, stream_target, write_target};

static TABLE: Table = Table {
    name: "audio",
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
    ..Table::NONE
};

const DEFAULT_MAX_VOLUME: f64 = 100.0;

type Key = (Target, Part);

pub struct AudioService {
    backed: Rc<Backed<dyn Backend>>,
    setter: Rc<Setter<Key>>,
    max_volume: Rc<Cell<f64>>,
}

impl AudioService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        let max_volume = Rc::new(Cell::new(DEFAULT_MAX_VOLUME));
        let max = max_volume.clone();
        let backed = Backed::new(&TABLE, backend, follow, move |s| values(s, max.get()));
        Rc::new_cyclic(|weak: &Weak<Self>| Self {
            backed,
            setter: Setter::new(sender(weak.clone())),
            max_volume,
        })
    }

    /// Swaps the backend: tests fake the server with it.
    pub fn use_backend(&self, backend: Rc<dyn Backend>) {
        self.backed.use_backend(backend);
    }

    fn send(&self, request: Request, feed: &str) {
        self.backed.feeds().touch(feed);
        self.backed.backend().send(request, Box::new(log_failure));
    }
}

fn follow(feeds: &Feeds) -> Follow {
    Follow { devices: feeds.running("devices"), streams: feeds.running("streams") }
}

impl Service for AudioService {
    fn published(&self) -> &Rc<Published> {
        self.backed.published()
    }

    fn call(&self, method: &str, args: &[Value]) -> Result<Value, HostError> {
        let id = |i| id_arg("audio", method, args, i);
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
        Some(self.backed.feeds())
    }

    fn write(
        &self,
        list: Option<&str>,
        id: &Value,
        field: &str,
        value: &Value,
    ) -> Result<(), HostError> {
        let snapshot = self.backed.backend().snapshot();
        let (target, part) = write_target(&snapshot, list, id, field)?;
        let value = checked(part, value, self.max_volume.get())
            .ok_or_else(|| HostError::invalid(format!("audio: {field}: {}", expected(part))))?;
        let feed = match target {
            Target::Sink(_) | Target::Source(_) => "devices",
            Target::Stream(_) | Target::Recording(_) => "streams",
        };
        self.backed.feeds().touch(feed);
        let current = current(&snapshot, &target, part);
        self.setter.write((target, part), value, &current);
        Ok(())
    }

    fn reset_option(&self, _: &str) {
        if self.max_volume.replace(DEFAULT_MAX_VOLUME) != DEFAULT_MAX_VOLUME {
            self.backed.refresh();
        }
    }

    fn set_option(&self, name: &str, value: &Value) -> Result<(), String> {
        self.max_volume.set(max_volume(name, value)?);
        self.backed.refresh();
        Ok(())
    }
}

/// Checks `services.audio.<name>` without a service.
pub(super) fn check_option(name: &str, value: &Value) -> Result<(), String> {
    max_volume(name, value).map(drop)
}

fn max_volume(name: &str, value: &Value) -> Result<f64, String> {
    match (name, value.as_f64()) {
        ("max_volume", Some(v)) if v.is_finite() && v >= 0.0 => Ok(v),
        ("max_volume", _) => Err("a percentage, such as 150".into()),
        _ => Err("not an option".into()),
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
        service.backed.backend().send(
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

#[cfg(test)]
mod tests {
    use super::*;
    use crate::audio::fake::Fake;
    use crate::audio::{Device, Snapshot, Stream};
    use crate::testing::on_main_context;
    use crate::testing::typedefs::assert_typedefs_match;

    fn dev(id: &str, volume: f64) -> Device {
        Device { id: id.into(), name: id.to_uppercase(), volume: Some(volume), ..Device::default() }
    }

    fn snapshot() -> Snapshot {
        Snapshot {
            available: true,
            default_sink: Some("speakers".into()),
            default_source: Some("mic".into()),
            sinks: vec![dev("headphones", 30.0), dev("speakers", 40.0)],
            sources: vec![dev("mic", 70.0)],
            streams: vec![Stream { id: 5, volume: Some(80.0), ..Stream::default() }],
            recordings: vec![],
        }
    }

    fn faked() -> (Rc<AudioService>, Rc<Fake>) {
        let fake = Rc::new(Fake::default());
        let service = AudioService::new(fake.clone());
        service.backed.feeds().set_linger(std::time::Duration::ZERO);
        fake.set(snapshot());
        (service, fake)
    }

    #[test]
    fn the_defaults_and_their_levels_are_published() {
        let (service, _) = faked();
        let values = service.backed.published().values();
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
        let devices = service.backed.feeds().acquire("devices");
        assert_eq!(fake.following(), Follow { devices: true, streams: false });
        let streams = service.backed.feeds().acquire("streams");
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
        let _devices = service.backed.feeds().acquire("devices");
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
        assert_eq!(*service.backed.published().values().get("volume"), Value::from(100.0));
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
        assert_eq!(*service.backed.published().values().get("max_volume"), Value::from(150.0));
        assert!(service.set_option("max_volume", &"x".into()).is_err());
    }

    #[test]
    fn max_volume_before_the_first_snapshot_keeps_the_fields_pending() {
        let service = AudioService::new(Rc::new(Fake::default()));
        service.set_option("max_volume", &150i64.into()).expect("an option");
        let published = service.backed.published();
        assert!(!published.is_ready());
        assert_eq!(*published.values().get("max_volume"), Value::from(150.0));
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
        assert_eq!(*service.backed.published().values().get("sink"), Value::from("headphones"));
    }

    #[test]
    fn the_svc_js_typedefs_name_what_it_publishes() {
        let (service, fake) = faked();
        let recording = Stream { id: 6, ..Stream::default() };
        fake.set(Snapshot { recordings: vec![recording], ..snapshot() });
        assert_typedefs_match(service.backed.published());
    }
}
