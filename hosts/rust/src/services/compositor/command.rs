// Compositor commands (services.md, `svc.compositor` methods): each returns at once and is
// confirmed by the lists changing; a backend logs a failure.
use super::caps::Cap;

/// Ids are the lists' ids.
#[derive(Clone, Debug, PartialEq)]
pub enum Command {
    FocusWorkspace(String),
    FocusWindow(String),
    CloseWindow(String),
    MoveWindow { window: String, workspace: String },
    SetKeyboardLayout(usize),
    NextKeyboardLayout,
    ToggleOverview,
    PowerOffMonitors,
    Quit,
}

impl Command {
    /// The JS method's name, for errors.
    pub fn name(&self) -> &'static str {
        match self {
            Command::FocusWorkspace(_) => "focus_workspace",
            Command::FocusWindow(_) => "focus",
            Command::CloseWindow(_) => "close",
            Command::MoveWindow { .. } => "move_to",
            Command::SetKeyboardLayout(_) => "set_keyboard_layout_index",
            Command::NextKeyboardLayout => "next_keyboard_layout",
            Command::ToggleOverview => "toggle_overview",
            Command::PowerOffMonitors => "power_off_monitors",
            Command::Quit => "quit",
        }
    }

    /// The capability the backend must have to run it.
    pub fn needs(&self) -> Cap {
        match self {
            Command::FocusWorkspace(_) => Cap::Workspaces,
            Command::FocusWindow(_) | Command::CloseWindow(_) => Cap::Windows,
            Command::MoveWindow { .. } => Cap::MoveWindows,
            Command::SetKeyboardLayout(_) | Command::NextKeyboardLayout => Cap::KeyboardLayout,
            Command::ToggleOverview => Cap::Overview,
            Command::PowerOffMonitors => Cap::PowerOffMonitors,
            Command::Quit => Cap::Quit,
        }
    }
}
