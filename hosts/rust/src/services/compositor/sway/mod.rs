// The Sway backend (capabilities.md): Sway's i3 IPC on `$SWAYSOCK` (sway-ipc(7)). One connection
// is subscribed to the events; mode and title changes apply in place, the rest fetch a new
// snapshot (`GET_WORKSPACES`, `GET_TREE`, `GET_INPUTS`, `GET_BINDING_STATE`), each request and
// command on a connection of its own.
mod ipc;
mod live;
mod messages;
mod requests;
mod state;

use std::cell::RefCell;
use std::rc::Rc;

use futures_util::future::LocalBoxFuture;

use super::backend::{Backend, Wayland, spawn_logged};
use super::caps::{Cap, Caps};
use super::command::Command;
use super::items::Items;
use super::refetch;
use live::{Live, Subscription};

/// What Sway offers over IPC. It has no scrolling layout or overview, and a dropdown gets no keys
/// (measured).
fn ipc_caps() -> Caps {
    Caps::of(&[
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
    ])
}

pub struct Sway {
    socket: Option<String>,
    /// Once connected: the state the events keep.
    live: RefCell<Option<Rc<Live>>>,
    /// While running: the event subscription.
    running: RefCell<Option<Subscription>>,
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
        _: &'a Wayland<'a>,
        items: &Rc<Items>,
    ) -> LocalBoxFuture<'a, Result<Caps, String>> {
        let items = items.clone();
        Box::pin(async move {
            *self.running.borrow_mut() = Some(self.connect(&items).await?);
            Ok(ipc_caps())
        })
    }

    // Sway names outputs by connector already.
    fn outputs_changed(&self) {}

    fn run(&self, command: Command) -> Result<(), String> {
        let line = requests::request(&command, |id| self.workspace_name(id))?;
        let socket = self.socket.clone().ok_or("SWAYSOCK isn't set")?;
        spawn_logged(command.name(), async move { run_command(&socket, &line).await });
        Ok(())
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
