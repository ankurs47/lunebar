// The Sway backend (capabilities.md): Sway's i3 IPC on `$SWAYSOCK` (sway-ipc(7)). One connection
// is subscribed to the events; mode and title changes apply in place, the rest fetch a new
// snapshot (`GET_WORKSPACES`, `GET_TREE`, `GET_INPUTS`, `GET_BINDING_STATE`), each request and
// command on a connection of its own. Blur and window capture come from the Wayland globals.
mod ipc;
mod live;
mod messages;
mod requests;
mod state;

use std::cell::RefCell;
use std::rc::Rc;

use futures_util::future::LocalBoxFuture;
use gtk::glib;
use wayland_client::Connection;

use super::backend::Backend;
use super::caps::{Cap, Caps};
use super::command::Command;
use super::items::Items;
use super::refetch;
use crate::wayland::{Globals, Registry};
use live::{Live, Subscription};

/// What Sway offers over IPC, plus blur, window capture and idle inhibit if the compositor has
/// their globals.
/// It has no scrolling layout or overview, and a dropdown gets no keys (measured).
fn caps_from(globals: &Globals) -> Caps {
    let ipc = Caps::of(&[
        Cap::Workspaces,
        Cap::Windows,
        Cap::WindowWorkspaces,
        Cap::MoveWindows,
        Cap::Urgent,
        Cap::Fullscreen,
        Cap::KeyboardLayout,
        Cap::Modes,
        Cap::PowerOffMonitors,
        Cap::Quit,
    ]);
    let capture = globals.has("ext_image_copy_capture_manager_v1")
        && globals.has("ext_foreign_toplevel_image_capture_source_manager_v1");
    let pairs = [
        (Cap::Blur, globals.has("ext_background_effect_manager_v1")),
        (Cap::WindowCapture, capture),
        (Cap::StayAwake, globals.has("zwp_idle_inhibit_manager_v1")),
    ];
    pairs.into_iter().filter(|(_, has)| *has).fold(ipc, |caps, (c, _)| caps.with(c))
}

pub struct Sway {
    socket: Option<String>,
    /// Once connected: the state the events keep.
    live: RefCell<Option<Rc<Live>>>,
    /// While running: the event subscription and the probe's queue.
    running: RefCell<Option<(Subscription, Registry)>>,
}

impl Sway {
    /// The backend for Sway's socket at `socket` (`$SWAYSOCK`).
    pub fn new(socket: Option<String>) -> Self {
        Self { socket, live: RefCell::default(), running: RefCell::default() }
    }

    /// The subscription, once the first snapshot is in `items`.
    async fn connect(&self, items: &Rc<Items>) -> Result<Subscription, String> {
        let socket = self.socket.clone().ok_or("SWAYSOCK isn't set")?;
        let live = Live::new(socket, Rc::downgrade(items));
        // Events from here on aren't missed: the snapshot comes after the subscription.
        let events = live.listen().await?;
        refetch::first_snapshot(&live).await?;
        *self.live.borrow_mut() = Some(live);
        Ok(events)
    }

    fn workspace_name(&self, id: &str) -> Option<String> {
        let live = self.live.borrow();
        live.as_ref().and_then(|live| live.state.borrow().workspace_name(id))
    }
}

impl Backend for Sway {
    fn name(&self) -> &'static str {
        "sway"
    }

    fn start<'a>(
        &'a self,
        wayland: &'a Connection,
        items: &Rc<Items>,
    ) -> LocalBoxFuture<'a, Result<Caps, String>> {
        let items = items.clone();
        Box::pin(async move {
            // Sway first: without it, generic takes over and probes for itself.
            let events = self.connect(&items).await?;
            let registry = Registry::probe(wayland).await?;
            let caps = caps_from(&registry.globals);
            *self.running.borrow_mut() = Some((events, registry));
            Ok(caps)
        })
    }

    // Sway names outputs by connector already.
    fn outputs_changed(&self) {}

    fn run(&self, command: Command) {
        let name = command.name();
        let request = requests::request(&command, |id| self.workspace_name(id));
        let (Some(socket), Ok(line)) = (self.socket.clone(), request.as_ref()) else {
            let e = request.err().unwrap_or_else(|| "SWAYSOCK isn't set".to_owned());
            return log::warn!(target: "compositor", "{name}: {e}");
        };
        let line = line.clone();
        glib::spawn_future_local(async move {
            if let Err(e) = run_command(&socket, &line).await {
                log::warn!(target: "compositor", "{name}: {e}");
            }
        });
    }

    fn stop(&self) {
        self.running.borrow_mut().take();
        self.live.borrow_mut().take();
    }
}

async fn run_command(socket: &str, line: &str) -> Result<(), String> {
    let replies = ipc::ask(socket, &[(ipc::RUN_COMMAND, line)]).await?;
    messages::outcome(replies.first().map_or("", String::as_str))
}

#[cfg(test)]
mod tests;
