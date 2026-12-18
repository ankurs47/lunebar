// The Hyprland backend (capabilities.md): Hyprland's two sockets in
// `$XDG_RUNTIME_DIR/hypr/$HYPRLAND_INSTANCE_SIGNATURE/`. The event stream (`.socket2.sock`) says
// what changed; a few events apply in place, the rest make the backend fetch a new snapshot over
// the request socket (`.socket.sock`), which takes one request per connection. Blur and window
// capture come from the Wayland globals.
mod events;
mod live;
mod messages;
mod requests;
mod state;

use std::cell::{Cell, RefCell};
use std::rc::Rc;
use std::time::Duration;

use futures_util::future::LocalBoxFuture;
use gtk::gio::prelude::*;
use gtk::{gio, glib};
use wayland_client::Connection;

use super::backend::Backend;
use super::caps::{Cap, Caps};
use super::command::Command;
use super::items::Items;
use super::refetch;
use super::within;
use crate::host::streams::Stream;
use crate::wayland::{Globals, Registry};
use live::Live;
use requests::Syntax;

/// What Hyprland offers over IPC, plus blur, window capture and idle inhibit if the compositor has
/// their globals. Its IPC reports no scrolling-layout columns. A dropdown and its entries get keys (measured).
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
        Cap::PopupKeys,
        Cap::EntryKeys,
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

// How long one request may take.
const ANSWER_TIMEOUT: Duration = Duration::from_secs(2);

/// The paths of Hyprland's sockets.
#[derive(Clone)]
struct Sockets {
    requests: String,
    events: String,
}

pub struct Hyprland {
    sockets: Option<Sockets>,
    syntax: Cell<Syntax>,
    /// While running: the event stream, the state it keeps, and the probe's queue.
    running: RefCell<Option<(Stream, Rc<Live>, Registry)>>,
}

impl Hyprland {
    /// The backend for the instance `signature` (`$HYPRLAND_INSTANCE_SIGNATURE`) under `runtime`
    /// (`$XDG_RUNTIME_DIR`).
    pub fn new(runtime: Option<String>, signature: Option<String>) -> Self {
        let sockets = runtime.zip(signature).map(|(runtime, signature)| {
            let dir = format!("{runtime}/hypr/{signature}");
            Sockets {
                requests: format!("{dir}/.socket.sock"),
                events: format!("{dir}/.socket2.sock"),
            }
        });
        Self { sockets, syntax: Cell::default(), running: RefCell::default() }
    }

    /// The event stream and its state, once the first snapshot is in `items`.
    async fn connect(&self, items: &Rc<Items>) -> Result<(Stream, Rc<Live>), String> {
        let sockets = self.sockets.clone().ok_or("HYPRLAND_INSTANCE_SIGNATURE isn't set")?;
        let status = ask(&sockets.requests, "j/status").await?;
        self.syntax.set(if messages::lua_config(&status) { Syntax::Lua } else { Syntax::Hyprlang });
        let live = Live::new(sockets.requests, Rc::downgrade(items));
        // Events from here on aren't missed: the snapshot comes after the stream is open.
        let events = live.listen(&sockets.events).await?;
        refetch::first_snapshot(&live).await?;
        Ok((events, live))
    }
}

impl Backend for Hyprland {
    fn name(&self) -> &'static str {
        "hyprland"
    }

    fn start<'a>(
        &'a self,
        wayland: &'a Connection,
        items: &Rc<Items>,
    ) -> LocalBoxFuture<'a, Result<Caps, String>> {
        let items = items.clone();
        Box::pin(async move {
            // Hyprland first: without it, generic takes over and probes for itself.
            let (events, live) = self.connect(&items).await?;
            let registry = Registry::probe(wayland).await?;
            let caps = caps_from(&registry.globals);
            *self.running.borrow_mut() = Some((events, live, registry));
            Ok(caps)
        })
    }

    // Hyprland names monitors by connector already.
    fn outputs_changed(&self) {}

    fn run(&self, command: Command) {
        let name = command.name();
        let request = requests::request(&command, self.syntax.get());
        let (Some(sockets), Ok(line)) = (self.sockets.clone(), request.as_ref()) else {
            let e = request.err().unwrap_or_else(|| "HYPRLAND_INSTANCE_SIGNATURE isn't set".into());
            return log::warn!(target: "compositor", "{name}: {e}");
        };
        let line = line.clone();
        glib::spawn_future_local(async move {
            if let Err(e) = dispatch(&sockets.requests, &line).await {
                log::warn!(target: "compositor", "{name}: {e}");
            }
        });
    }

    fn stop(&self) {
        self.running.borrow_mut().take();
    }
}

/// Runs one command request; Hyprland answers `ok` or says what went wrong.
async fn dispatch(path: &str, request: &str) -> Result<(), String> {
    let answer = ask(path, request).await?;
    if answer.trim() == "ok" { Ok(()) } else { Err(answer.trim().to_owned()) }
}

/// Sends `request` on a connection of its own and reads the answer to its end, as `hyprctl` does.
async fn ask(path: &str, request: &str) -> Result<String, String> {
    let exchange = async {
        let address = gio::UnixSocketAddress::new(std::path::Path::new(path));
        let connection = gio::SocketClient::new().connect_future(&address).await?;
        let request = request.as_bytes().to_vec();
        connection
            .output_stream()
            .write_all_future(request, glib::Priority::DEFAULT)
            .await
            .map_err(|(_, e)| e)?;
        read_to_end(&connection.input_stream()).await
    };
    within(ANSWER_TIMEOUT, async { exchange.await.map_err(|e| format!("{path}: {e}")) }).await
}

async fn read_to_end(input: &gio::InputStream) -> Result<String, glib::Error> {
    let mut answer = Vec::new();
    loop {
        let chunk = input.read_bytes_future(64 * 1024, glib::Priority::DEFAULT).await?;
        if chunk.is_empty() {
            return Ok(String::from_utf8_lossy(&answer).into_owned());
        }
        answer.extend_from_slice(&chunk);
    }
}

#[cfg(test)]
mod tests;
