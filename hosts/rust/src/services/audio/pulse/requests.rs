// Sending requests: each is answered exactly once, so the service's setter never waits forever.
// A request made before the connection is ready (and its first fetches done, which bring the
// channel volumes a level is set from) waits at the backend's gate, for at most REQUEST_TIMEOUT,
// and so does one in flight, since libpulse may never call back. Requests in flight when the
// connection goes are failed, since libpulse never calls their callbacks then.
use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::future::Future;
use std::rc::Rc;
use std::time::Duration;

use futures_channel::oneshot;
use libpulse_binding::context::introspect::Introspector;

use super::Pulse;
use crate::platform::guard::Timer;
use crate::services::audio::convert;
use crate::services::audio::{Request, Target};
use crate::services::core::source::Write;

pub(super) const REQUEST_TIMEOUT: Duration = Duration::from_secs(5);

type Answer = oneshot::Sender<Result<(), String>>;

/// A request sent and not yet answered, and the timer that gives up on it.
struct Pending {
    answer: Answer,
    _timeout: Timer,
}

pub(super) struct InFlight {
    pending: Rc<RefCell<HashMap<u64, Pending>>>,
    next_id: Cell<u64>,
    /// How long a request may go unanswered.
    timeout: Duration,
}

impl InFlight {
    pub(super) fn new(timeout: Duration) -> Self {
        Self { pending: Rc::default(), next_id: Cell::default(), timeout }
    }

    /// Fails every request in flight with `reason`.
    pub(super) fn fail_all(&self, reason: &str) {
        let pending: Vec<Pending> = self.pending.borrow_mut().drain().map(|(_, p)| p).collect();
        pending.into_iter().for_each(|p| drop(p.answer.send(Err(reason.to_owned()))));
    }

    /// Starts tracking a request; the future ends with the answer, or with a timeout.
    fn track(&self) -> (u64, impl Future<Output = Result<(), String>> + use<>) {
        let id = self.next_id.get() + 1;
        self.next_id.set(id);
        let (answer, answered) = oneshot::channel();
        let timeout = Timer::default();
        let pending = Rc::downgrade(&self.pending);
        timeout.once(self.timeout, move || {
            let Some(pending) = pending.upgrade() else { return };
            let timed_out = pending.borrow_mut().remove(&id);
            let reason = "the audio server didn't answer".to_owned();
            timed_out.into_iter().for_each(|p| drop(p.answer.send(Err(reason.clone()))));
        });
        self.pending.borrow_mut().insert(id, Pending { answer, _timeout: timeout });
        let ended = async move { answered.await.unwrap_or_else(|_| Err("not connected".into())) };
        (id, ended)
    }

    // Called outside the borrow: the receiver may send the next request.
    fn answer(&self, id: u64, result: Result<(), String>) {
        let pending = self.pending.borrow_mut().remove(&id);
        if let Some(pending) = pending {
            let _ = pending.answer.send(result);
        }
    }
}

impl Drop for InFlight {
    fn drop(&mut self) {
        self.fail_all("the audio backend is gone");
    }
}

impl Pulse {
    /// Sends `request` once the connection is ready, as a write that ends with the answer.
    pub(super) fn write(&self, request: Request) -> Write {
        let ready = self.gate.wait();
        let weak = self.weak.clone();
        Box::pin(async move {
            ready.await?;
            let pulse = weak.upgrade().ok_or("the audio backend is gone")?;
            let ended = pulse.run(request);
            drop(pulse);
            ended.await
        })
    }

    // Starts the request on the connection; the future it returns ends with the server's answer.
    fn run(&self, request: Request) -> impl Future<Output = Result<(), String>> + use<> {
        let (id, ended) = self.in_flight.track();
        let weak = self.weak.clone();
        let answered = move |ok: bool| {
            let result = if ok { Ok(()) } else { Err("the audio server refused it".to_owned()) };
            if let Some(p) = weak.upgrade() {
                p.in_flight.answer(id, result);
            }
        };
        let Some(connection) = self.connection() else {
            self.in_flight.answer(id, Err("not connected".to_owned()));
            return ended;
        };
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
                self.change(introspect, &request, Box::new(answered.clone()))
            }
        };
        if !sent {
            self.in_flight.answer(id, Err(format!("the audio server can't apply {request:?}")));
        }
        ended
    }

    // Sends a change through the introspection API; false when the request names nothing it can
    // change, or a level for an item whose channels aren't known.
    fn change(&self, mut i: Introspector, request: &Request, cb: Box<dyn FnMut(bool)>) -> bool {
        let cb = Some(cb);
        match request {
            Request::Volume(target, percent) => {
                let Some(volumes) = self.volumes.borrow().get(target).copied() else {
                    return false;
                };
                let v = convert::scaled(volumes, *percent);
                match target {
                    Target::Sink(n) => drop(i.set_sink_volume_by_name(n, &v, cb)),
                    Target::Source(n) => drop(i.set_source_volume_by_name(n, &v, cb)),
                    Target::Stream(x) => drop(i.set_sink_input_volume(*x, &v, cb)),
                    Target::Recording(x) => drop(i.set_source_output_volume(*x, &v, cb)),
                }
            }
            Request::Mute(target, m) => match target {
                Target::Sink(n) => drop(i.set_sink_mute_by_name(n, *m, cb)),
                Target::Source(n) => drop(i.set_source_mute_by_name(n, *m, cb)),
                Target::Stream(x) => drop(i.set_sink_input_mute(*x, *m, cb)),
                Target::Recording(x) => drop(i.set_source_output_mute(*x, *m, cb)),
            },
            Request::Port(Target::Sink(n), port) => drop(i.set_sink_port_by_name(n, port, cb)),
            Request::Port(Target::Source(n), port) => {
                drop(i.set_source_port_by_name(n, port, cb));
            }
            Request::Move(Target::Stream(x), to) => drop(i.move_sink_input_by_name(*x, to, cb)),
            Request::Move(Target::Recording(x), to) => {
                drop(i.move_source_output_by_name(*x, to, cb));
            }
            _ => return false,
        }
        true
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::{on_main_context, run_until};

    #[test]
    fn a_request_the_server_never_answers_ends_after_the_timeout() {
        on_main_context(|| {
            let in_flight = InFlight::new(Duration::from_millis(30));
            let (_id, ended) = in_flight.track();
            let result = std::rc::Rc::new(RefCell::new(None));
            let slot = result.clone();
            gtk::glib::spawn_future_local(async move { *slot.borrow_mut() = Some(ended.await) });
            assert!(run_until(|| result.borrow().is_some()));
            assert_eq!(result.take(), Some(Err("the audio server didn't answer".to_owned())));
            assert!(in_flight.pending.borrow().is_empty(), "its entry and timer are gone");
        });
    }

    #[test]
    fn losing_the_server_fails_what_is_in_flight() {
        on_main_context(|| {
            let pulse = Pulse::new();
            let (_id, ended) = pulse.in_flight.track();
            pulse.in_flight.fail_all("lost");
            assert_eq!(futures_util::FutureExt::now_or_never(ended), Some(Err("lost".to_owned())));
            assert!(pulse.in_flight.pending.borrow().is_empty());
        });
    }
}
