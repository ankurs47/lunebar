// Sending requests: each is answered exactly once, so the service's setter never waits forever.
// Requests made before the connection is ready (and its first fetches done, which bring the
// channel volumes a level is set from) wait, for at most REQUEST_TIMEOUT. Requests in flight when
// the connection goes are answered `false`, since libpulse never calls their callbacks then.
use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::time::Duration;

use gtk::glib;
use libpulse_binding::context::introspect::Introspector;

use super::{Done, Pulse};
use crate::audio::convert;
use crate::audio::{Request, Target};

const REQUEST_TIMEOUT: Duration = Duration::from_secs(5);

#[derive(Default)]
pub(super) struct Waiting {
    queue: RefCell<Vec<(Request, Done)>>,
    timeout: RefCell<Option<glib::SourceId>>,
    in_flight: RefCell<HashMap<u64, Done>>,
    next_id: Cell<u64>,
}

impl Waiting {
    fn take_queue(&self) -> Vec<(Request, Done)> {
        if let Some(source) = self.timeout.borrow_mut().take() {
            source.remove();
        }
        self.queue.take()
    }

    /// Answers `false` to every request waiting or in flight.
    pub(super) fn fail_all(&self) {
        self.fail_queued();
        let in_flight: Vec<Done> = self.in_flight.borrow_mut().drain().map(|(_, d)| d).collect();
        in_flight.into_iter().for_each(|done| done(false));
    }

    /// Answers `false` to the requests still waiting to be sent.
    fn fail_queued(&self) {
        let queued = self.take_queue();
        if !queued.is_empty() {
            log::warn!(target: "audio", "not connected to the audio server; requests dropped");
        }
        queued.into_iter().for_each(|(_, done)| done(false));
    }

    fn track(&self, done: Done) -> u64 {
        let id = self.next_id.get() + 1;
        self.next_id.set(id);
        self.in_flight.borrow_mut().insert(id, done);
        id
    }

    // Called outside the borrow: `done` may send the next request.
    fn answer(&self, id: u64, ok: bool) {
        let done = self.in_flight.borrow_mut().remove(&id);
        if let Some(done) = done {
            done(ok);
        }
    }
}

impl Drop for Waiting {
    fn drop(&mut self) {
        self.fail_all();
    }
}

impl Pulse {
    pub(super) fn wait(&self, request: Request, done: Done) {
        self.waiting.queue.borrow_mut().push((request, done));
        if self.waiting.timeout.borrow().is_some() {
            return;
        }
        let weak = self.weak.clone();
        let source = glib::timeout_add_local_once(REQUEST_TIMEOUT, move || {
            if let Some(p) = weak.upgrade() {
                p.waiting.timeout.borrow_mut().take();
                p.waiting.fail_queued();
            }
        });
        *self.waiting.timeout.borrow_mut() = Some(source);
    }

    pub(super) fn send_waiting(&self) {
        for (request, done) in self.waiting.take_queue() {
            self.run(request, done);
        }
    }

    pub(super) fn run(&self, request: Request, done: Done) {
        let id = self.waiting.track(done);
        let weak = self.weak.clone();
        let answered = move |ok: bool| {
            if let Some(p) = weak.upgrade() {
                p.waiting.answer(id, ok);
            }
        };
        let Some(connection) = self.connection() else { return answered(false) };
        let sent = match &request {
            Request::MakeDefault(Target::Sink(name)) => {
                drop(connection.context.borrow_mut().set_default_sink(name, answered.clone()));
                true
            }
            Request::MakeDefault(Target::Source(name)) => {
                drop(connection.context.borrow_mut().set_default_source(name, answered.clone()));
                true
            }
            _ => {
                let introspect = connection.context.borrow().introspect();
                self.change(introspect, request, Box::new(answered.clone()))
            }
        };
        if !sent {
            answered(false);
        }
    }

    // Sends a change through the introspection API; false when the request names nothing it can
    // change, or a level for an item whose channels aren't known.
    fn change(&self, mut i: Introspector, request: Request, cb: Box<dyn FnMut(bool)>) -> bool {
        let cb = Some(cb);
        match request {
            Request::Volume(target, percent) => {
                let Some(volumes) = self.volumes.borrow().get(&target).copied() else {
                    return false;
                };
                let v = convert::scaled(volumes, percent);
                match target {
                    Target::Sink(n) => drop(i.set_sink_volume_by_name(&n, &v, cb)),
                    Target::Source(n) => drop(i.set_source_volume_by_name(&n, &v, cb)),
                    Target::Stream(x) => drop(i.set_sink_input_volume(x, &v, cb)),
                    Target::Recording(x) => drop(i.set_source_output_volume(x, &v, cb)),
                }
            }
            Request::Mute(target, m) => match target {
                Target::Sink(n) => drop(i.set_sink_mute_by_name(&n, m, cb)),
                Target::Source(n) => drop(i.set_source_mute_by_name(&n, m, cb)),
                Target::Stream(x) => drop(i.set_sink_input_mute(x, m, cb)),
                Target::Recording(x) => drop(i.set_source_output_mute(x, m, cb)),
            },
            Request::Port(Target::Sink(n), port) => drop(i.set_sink_port_by_name(&n, &port, cb)),
            Request::Port(Target::Source(n), port) => {
                drop(i.set_source_port_by_name(&n, &port, cb));
            }
            Request::Move(Target::Stream(x), to) => drop(i.move_sink_input_by_name(x, &to, cb)),
            Request::Move(Target::Recording(x), to) => {
                drop(i.move_source_output_by_name(x, &to, cb));
            }
            _ => return false,
        }
        true
    }
}
