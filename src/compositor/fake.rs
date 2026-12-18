// A backend for `lunebar --test` (tests/js): the test sets the lists and capabilities, and reads
// back the commands JS ran. Never chosen for a bar.
use std::cell::RefCell;
use std::rc::Rc;

use futures_util::future::LocalBoxFuture;
use wayland_client::Connection;

use super::backend::Backend;
use super::caps::Caps;
use super::command::Command;
use super::items::Items;

#[derive(Default)]
pub struct Fake {
    commands: RefCell<Vec<Command>>,
}

impl Fake {
    /// The commands run since the last call, oldest first.
    pub fn take_commands(&self) -> Vec<Command> {
        self.commands.take()
    }
}

impl Backend for Fake {
    fn name(&self) -> &'static str {
        "fake"
    }

    fn start<'a>(
        &'a self,
        _: &'a Connection,
        _: &Rc<Items>,
    ) -> LocalBoxFuture<'a, Result<Caps, String>> {
        Box::pin(async { Ok(Caps::default()) })
    }

    fn outputs_changed(&self) {}

    fn run(&self, command: Command) -> Result<(), String> {
        self.commands.borrow_mut().push(command);
        Ok(())
    }

    fn stop(&self) {}
}
