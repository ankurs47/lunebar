// The Niri backend (capabilities.md): Niri's JSON IPC on `$NIRI_SOCKET`. One connection is given
// over to the event stream, which sends the full state on connecting and then each change; each
// command opens one of its own. Blur comes from the Wayland globals.
mod events;
mod requests;
mod state;

use std::cell::RefCell;
use std::rc::{Rc, Weak};
use std::time::Duration;

use futures_channel::oneshot;
use futures_util::future::LocalBoxFuture;
use gtk::{gio, glib};
use wayland_client::Connection;

use super::backend::Backend;
use super::caps::{Cap, Caps};
use super::command::Command;
use super::items::Items;
use super::within;
use crate::host::streams::{Ended, Stream};
use crate::wayland::{Globals, Registry};
use state::State;

/// What Niri offers over IPC, plus blur and idle inhibit if the compositor has their globals.
/// Niri's IPC reports no fullscreen state, and it has no per-window capture. A dropdown's entry
/// gets keys once the bar asks for them (measured, #70).
fn caps_from(globals: &Globals) -> Caps {
    let ipc = Caps::of(&[
        Cap::EntryKeys,
        Cap::Workspaces,
        Cap::Windows,
        Cap::WindowWorkspaces,
        Cap::MoveWindows,
        Cap::Urgent,
        Cap::Columns,
        Cap::KeyboardLayout,
        Cap::Overview,
        Cap::PowerOffMonitors,
        Cap::Quit,
    ]);
    let pairs = [
        (Cap::Blur, globals.has("ext_background_effect_manager_v1")),
        (Cap::StayAwake, globals.has("zwp_idle_inhibit_manager_v1")),
    ];
    pairs.into_iter().filter(|(_, has)| *has).fold(ipc, |caps, (c, _)| caps.with(c))
}

// How long a command waits for Niri's answer.
const ANSWER_TIMEOUT: Duration = Duration::from_secs(2);

pub struct Niri {
    socket: Option<String>,
    /// While running: the event stream, and the probe's queue, which takes the registry's events.
    running: RefCell<Option<(Stream, Registry)>>,
}

impl Niri {
    /// The backend for Niri's socket at `socket` (`$NIRI_SOCKET`).
    pub fn new(socket: Option<String>) -> Self {
        Self { socket, running: RefCell::default() }
    }

    /// The event stream, once its first snapshot is in `items`.
    async fn connect(&self, items: &Rc<Items>) -> Result<Stream, String> {
        let path = self.socket.as_deref().ok_or("NIRI_SOCKET isn't set")?;
        let (ready, snapshot) = oneshot::channel();
        let on_end = |ended: Ended| {
            let reason = ended.error.unwrap_or_else(|| "niri closed it".to_owned());
            log::warn!(target: "compositor", "niri event stream ended: {reason}");
        };
        let events = open(path, read_events(Rc::downgrade(items), ready), on_end).await?;
        events.write("\"EventStream\"\n");
        snapshot
            .await
            .map_err(|_| "the event stream ended before its first snapshot".to_owned())?;
        Ok(events)
    }
}

impl Backend for Niri {
    fn name(&self) -> &'static str {
        "niri"
    }

    fn start<'a>(
        &'a self,
        wayland: &'a Connection,
        items: &Rc<Items>,
    ) -> LocalBoxFuture<'a, Result<Caps, String>> {
        let items = items.clone();
        Box::pin(async move {
            // Niri first: without it, generic takes over and probes for itself.
            let events = self.connect(&items).await?;
            let registry = Registry::probe(wayland).await?;
            let caps = caps_from(&registry.globals);
            *self.running.borrow_mut() = Some((events, registry));
            Ok(caps)
        })
    }

    // Niri names outputs by connector already.
    fn outputs_changed(&self) {}

    fn run(&self, command: Command) {
        let name = command.name();
        let request = requests::request(&command);
        let (Some(path), Ok(line)) = (self.socket.clone(), request.as_ref()) else {
            let e = request.err().unwrap_or_else(|| "NIRI_SOCKET isn't set".to_owned());
            return log::warn!(target: "compositor", "{name}: {e}");
        };
        let line = line.clone();
        glib::spawn_future_local(async move {
            if let Err(e) = send(&path, &line).await {
                log::warn!(target: "compositor", "{name}: {e}");
            }
        });
    }

    fn stop(&self) {
        self.running.borrow_mut().take();
    }
}

async fn open(
    path: &str,
    on_lines: impl FnMut(String) + 'static,
    on_end: impl FnOnce(Ended) + 'static,
) -> Result<Stream, String> {
    Stream::connect(path, &gio::Cancellable::new(), on_lines, on_end)
        .await
        .map_err(|e| format!("can't connect to {path}: {e}"))
}

/// Sends one request on a connection of its own, as `niri msg` does, and waits for the answer.
/// No connection outlives its request, so a closed one can't lose later commands.
async fn send(path: &str, line: &str) -> Result<(), String> {
    let (answered, answer) = oneshot::channel();
    let mut answered = Some(answered);
    let on_lines = move |lines: String| {
        if let Some(answered) = answered.take() {
            let _ = answered.send(answer_in(&lines));
        }
    };
    // Open until the answer comes.
    let connection = open(path, on_lines, |_| {}).await?;
    connection.write(line);
    within(ANSWER_TIMEOUT, async {
        answer.await.unwrap_or_else(|_| Err("niri closed the connection unanswered".to_owned()))
    })
    .await
}

// Niri's answer is the first line: `{"Ok": ...}` or `{"Err": "..."}`.
fn answer_in(lines: &str) -> Result<(), String> {
    events::parse(lines.split('\n').next().unwrap_or_default()).map(|_| ())
}

// Applies each batch of events, then publishes the lists once the first snapshot is complete.
fn read_events(items: Weak<Items>, ready: oneshot::Sender<()>) -> impl FnMut(String) {
    let (mut state, mut ready) = (State::default(), Some(ready));
    move |lines| {
        let mut changed = false;
        for e in lines.split('\n').filter_map(event) {
            state.apply(e);
            changed = true;
        }
        if !changed || !state.ready() {
            return;
        }
        if let Some(items) = items.upgrade() {
            publish(&items, &state);
        }
        if let Some(ready) = ready.take() {
            let _ = ready.send(());
        }
    }
}

fn event(line: &str) -> Option<events::Event> {
    events::parse(line).unwrap_or_else(|e| {
        log::warn!(target: "compositor", "niri: {e}");
        None
    })
}

fn publish(items: &Items, state: &State) {
    items.set_workspaces(state.workspaces());
    items.set_windows(state.windows());
    items.set_keyboard_layouts(state.keyboard_layouts());
    items.set_overview(state.overview());
    items.changed();
}

#[cfg(test)]
mod tests;
