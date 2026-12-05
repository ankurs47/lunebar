// The Niri backend (capabilities.md): Niri's JSON IPC on `$NIRI_SOCKET`. One connection is given
// over to the event stream, which sends the full state on connecting and then each change; a
// second carries commands. Blur comes from the Wayland globals.
mod events;
mod requests;
mod state;

use std::cell::RefCell;
use std::rc::{Rc, Weak};

use futures_channel::oneshot;
use futures_util::future::LocalBoxFuture;
use gtk::gio;
use wayland_client::Connection;

use super::backend::Backend;
use super::caps::{Cap, Caps};
use super::command::Command;
use super::items::Items;
use crate::host::streams::{Ended, Stream};
use crate::wayland::{self, Globals};
use state::State;

/// What Niri offers over IPC, plus blur if the compositor has the global. Niri's IPC reports no
/// fullscreen state, and it has no per-window capture.
fn caps_from(globals: &Globals) -> Caps {
    let ipc = Caps::of(&[
        Cap::Workspaces,
        Cap::Windows,
        Cap::MoveWindows,
        Cap::Urgent,
        Cap::Columns,
        Cap::KeyboardLayout,
        Cap::Overview,
        Cap::PowerOffMonitors,
        Cap::Quit,
    ]);
    if globals.has("ext_background_effect_manager_v1") { ipc.with(Cap::Blur) } else { ipc }
}

pub struct Niri {
    socket: Option<String>,
    events: RefCell<Option<Stream>>,
    requests: RefCell<Option<Stream>>,
}

impl Niri {
    /// The backend for Niri's socket at `socket` (`$NIRI_SOCKET`).
    pub fn new(socket: Option<String>) -> Self {
        Self { socket, events: RefCell::default(), requests: RefCell::default() }
    }

    /// Opens both connections and waits for the first snapshot.
    async fn connect(&self, items: &Rc<Items>) -> Result<(), String> {
        let path = self.socket.as_deref().ok_or("NIRI_SOCKET isn't set")?;
        let (ready, snapshot) = oneshot::channel();
        let events = open(path, read_events(Rc::downgrade(items), ready), "event stream").await?;
        events.write("\"EventStream\"\n");
        *self.events.borrow_mut() = Some(events);
        *self.requests.borrow_mut() = Some(open(path, log_errors, "request connection").await?);
        snapshot.await.map_err(|_| "the event stream ended before its first snapshot".to_owned())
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
            let globals = wayland::globals(wayland).await?;
            self.connect(&items).await?;
            Ok(caps_from(&globals))
        })
    }

    // Niri names outputs by connector already.
    fn outputs_changed(&self) {}

    fn run(&self, command: Command) {
        let requests = self.requests.borrow();
        let Some(requests) = requests.as_ref() else {
            return log::warn!(target: "compositor", "{}: not connected to niri", command.name());
        };
        match requests::request(&command) {
            Ok(line) => requests.write(&line),
            Err(e) => log::warn!(target: "compositor", "{}: {e}", command.name()),
        }
    }

    fn stop(&self) {
        self.events.borrow_mut().take();
        self.requests.borrow_mut().take();
    }
}

async fn open(
    path: &str,
    on_lines: impl FnMut(String) + 'static,
    what: &'static str,
) -> Result<Stream, String> {
    let on_end = move |ended: Ended| {
        let reason = ended.error.unwrap_or_else(|| "niri closed it".to_owned());
        log::warn!(target: "compositor", "niri {what} ended: {reason}");
    };
    Stream::connect(path, &gio::Cancellable::new(), on_lines, on_end)
        .await
        .map_err(|e| format!("can't connect to {path}: {e}"))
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

// Niri answers each request; only failures matter.
fn log_errors(lines: String) {
    lines.split('\n').for_each(|line| {
        event(line);
    });
}

fn publish(items: &Items, state: &State) {
    items.set_workspaces(state.workspaces());
    items.set_windows(state.windows());
    items.set_keyboard_layouts(state.keyboard_layouts());
    items.set_overview(state.overview());
}

#[cfg(test)]
mod tests;
