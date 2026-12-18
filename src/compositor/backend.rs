// The interface every compositor backend implements (architecture.md, "Compositor backends").
use std::rc::Rc;

use futures_util::future::LocalBoxFuture;
use gtk::glib;
use wayland_client::Connection;

use super::caps::Caps;
use super::command::Command;
use super::items::Items;

pub trait Backend {
    /// What `svc.compositor.name` reports.
    fn name(&self) -> &'static str;

    /// Connects, probes the Wayland globals on `wayland` (GDK's connection) for the features that
    /// come from protocols, fills `items` with the first snapshot and keeps them up to date, and
    /// returns the capabilities.
    fn start<'a>(
        &'a self,
        wayland: &'a Connection,
        items: &Rc<Items>,
    ) -> LocalBoxFuture<'a, Result<Caps, String>>;

    /// GDK's outputs or their connector names changed.
    fn outputs_changed(&self);

    /// Starts `command`, which the backend's capabilities cover, and returns at once. An error
    /// means it can't be started (no request for it, no socket); one that comes later is logged.
    fn run(&self, command: Command) -> Result<(), String>;

    /// Disconnects; the lists stay as they were.
    fn stop(&self);
}

/// Sends a command's request in the background; `name` is the command's, for the log.
pub fn spawn_logged(name: &'static str, send: impl Future<Output = Result<(), String>> + 'static) {
    glib::spawn_future_local(async move {
        if let Err(e) = send.await {
            log::warn!(target: "compositor", "{name}: {e}");
        }
    });
}
