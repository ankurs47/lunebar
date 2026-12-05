// The interface every compositor backend implements (architecture.md, "Compositor backends").
use std::rc::Rc;

use futures_util::future::LocalBoxFuture;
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

    /// Runs `command`, which the backend's capabilities cover; failures are logged.
    fn run(&self, command: Command) {
        log::warn!(target: "compositor", "{}: {} isn't supported", self.name(), command.name());
    }

    /// Disconnects; the lists stay as they were.
    fn stop(&self);
}
