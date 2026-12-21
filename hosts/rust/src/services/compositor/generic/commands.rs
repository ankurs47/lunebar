// The commands the generic protocols can run: focusing a workspace (ext-workspace `activate` and
// the manager's `commit`), focusing a window (foreign-toplevel `activate` on the seat) and closing
// one. Everything else needs a compositor's own IPC.
use wayland_client::protocol::wl_seat::{self, WlSeat};
use wayland_client::{Connection, Dispatch, QueueHandle};

use super::State;
use crate::services::compositor::command::Command;

/// Whether the protocols can run `command`.
pub fn supported(command: &Command) -> bool {
    matches!(
        command,
        Command::FocusWorkspace(_) | Command::FocusWindow(_) | Command::CloseWindow(_)
    )
}

impl State {
    /// Sends the request for `command`, which `supported` says yes to.
    pub fn run(&self, command: &Command) -> Result<(), String> {
        match command {
            Command::FocusWorkspace(id) => self.focus_workspace(id),
            Command::FocusWindow(id) => self.focus_window(id),
            Command::CloseWindow(id) => {
                self.toplevel(id)?.close();
                Ok(())
            }
            other => Err(format!("{} isn't supported", other.name())),
        }
    }

    fn focus_workspace(&self, id: &str) -> Result<(), String> {
        let workspace = self
            .workspaces
            .handle_of(id)
            .and_then(|handle| self.workspace_handles.get(&handle))
            .ok_or_else(|| format!("no workspace {id}"))?;
        let manager = self.workspace_manager.as_ref().ok_or("no workspace manager")?;
        workspace.activate();
        manager.commit();
        Ok(())
    }

    fn focus_window(&self, id: &str) -> Result<(), String> {
        let seat = self.seat.as_ref().ok_or("the compositor has no seat")?;
        self.toplevel(id)?.activate(seat);
        Ok(())
    }

    fn toplevel(&self, id: &str) -> Result<&super::ToplevelHandle, String> {
        self.toplevels
            .handle_of(id)
            .and_then(|handle| self.toplevel_handles.get(&handle))
            .ok_or_else(|| format!("no window {id}"))
    }
}

// The seat is only the one a window is activated for; its events say nothing the bar needs.
impl Dispatch<WlSeat, ()> for State {
    fn event(
        _: &mut Self,
        _: &WlSeat,
        _: wl_seat::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn focus_and_close_are_supported_the_rest_are_not() {
        assert!(supported(&Command::FocusWorkspace("1".into())));
        assert!(supported(&Command::FocusWindow("1".into())));
        assert!(supported(&Command::CloseWindow("1".into())));
        assert!(!supported(&Command::MoveWindow { window: "1".into(), workspace: "2".into() }));
        assert!(!supported(&Command::PowerOffMonitors));
        assert!(!supported(&Command::Quit));
    }
}
