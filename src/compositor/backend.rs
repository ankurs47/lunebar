// The interface every compositor backend implements (architecture.md, "Compositor backends").
use std::rc::Rc;

use futures_util::future::LocalBoxFuture;
use gtk::glib;
use wayland_client::Connection;

use super::caps::Caps;
use super::command::Command;
use super::items::Items;
use crate::wayland::Registry;

/// What the compositor probed once, for the backend that starts.
pub struct Wayland<'a> {
    /// GDK's connection.
    pub connection: &'a Connection,
    /// The globals the compositor announced, and the registry to bind them from.
    pub registry: &'a Registry,
    pub display: &'a gtk::gdk::Display,
}

pub trait Backend {
    /// What `svc.compositor.name` reports.
    fn name(&self) -> &'static str;

    /// Connects, fills `items` with the first snapshot and keeps them up to date, and returns the
    /// capabilities of its own: what the globals give every backend (`caps::from_wayland_globals`)
    /// is added after.
    fn start<'a>(
        &'a self,
        wayland: &'a Wayland<'a>,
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
