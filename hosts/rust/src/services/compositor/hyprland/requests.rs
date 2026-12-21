// Commands as Hyprland requests, in the dispatch syntax of the config Hyprland runs: Lua
// (`hl.dsp.*`) or hyprlang's dispatchers. Ids are checked to be Hyprland's before they're written
// into a request, so nothing else can reach the Lua.
use crate::services::compositor::command::Command;

#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub enum Syntax {
    Lua,
    #[default]
    Hyprlang,
}

/// The request for `command`, or why there is none (an id that isn't Hyprland's).
pub fn request(command: &Command, syntax: Syntax) -> Result<String, String> {
    match command {
        // Not a dispatcher: the same whatever the config. `current` is the main keyboard.
        Command::SetKeyboardLayout(index) => Ok(format!("switchxkblayout current {index}")),
        Command::NextKeyboardLayout => Ok("switchxkblayout current next".to_owned()),
        Command::ToggleOverview => Err("Hyprland has no overview".to_owned()),
        _ if syntax == Syntax::Lua => Ok(format!("dispatch hl.dsp.{}", lua(command)?)),
        _ => Ok(format!("dispatch {}", hyprlang(command)?)),
    }
}

// Moving a window leaves focus where it is: the window is brought, not followed.
fn lua(command: &Command) -> Result<String, String> {
    Ok(match command {
        Command::FocusWorkspace(id) => format!("focus({{ workspace = {} }})", workspace(id)?),
        Command::FocusWindow(id) => format!("focus({{ window = \"{}\" }})", window(id)?),
        Command::CloseWindow(id) => format!("window.close({{ window = \"{}\" }})", window(id)?),
        Command::MoveWindow { window: id, workspace: target } => format!(
            "window.move({{ workspace = {}, window = \"{}\", follow = false }})",
            workspace(target)?,
            window(id)?
        ),
        Command::PowerOffMonitors => "dpms({ action = \"off\" })".to_owned(),
        Command::Quit => "exit()".to_owned(),
        _ => return Err(format!("{} isn't a dispatcher", command.name())),
    })
}

fn hyprlang(command: &Command) -> Result<String, String> {
    Ok(match command {
        Command::FocusWorkspace(id) => format!("workspace {}", workspace(id)?),
        Command::FocusWindow(id) => format!("focuswindow {}", window(id)?),
        Command::CloseWindow(id) => format!("closewindow {}", window(id)?),
        Command::MoveWindow { window: id, workspace: target } => {
            format!("movetoworkspacesilent {},{}", workspace(target)?, window(id)?)
        }
        Command::PowerOffMonitors => "dpms off".to_owned(),
        Command::Quit => "exit".to_owned(),
        _ => return Err(format!("{} isn't a dispatcher", command.name())),
    })
}

fn workspace(id: &str) -> Result<i64, String> {
    id.parse().map_err(|_| format!("no such workspace: {id:?}"))
}

// A window selector: `address:0x…`.
fn window(id: &str) -> Result<String, String> {
    u64::from_str_radix(id, 16).map_err(|_| format!("no such window: {id:?}"))?;
    Ok(format!("address:0x{id}"))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn both(command: Command) -> (String, String) {
        let lua = request(&command, Syntax::Lua).expect("a Lua request");
        (lua, request(&command, Syntax::Hyprlang).expect("a hyprlang request"))
    }

    #[test]
    fn commands_in_either_syntax() {
        let (lua, hyprlang) = both(Command::FocusWorkspace("3".into()));
        assert_eq!(lua, "dispatch hl.dsp.focus({ workspace = 3 })");
        assert_eq!(hyprlang, "dispatch workspace 3");
        let (lua, hyprlang) =
            both(Command::MoveWindow { window: "5653".into(), workspace: "2".into() });
        assert_eq!(
            lua,
            "dispatch hl.dsp.window.move({ workspace = 2, window = \"address:0x5653\", follow = false })"
        );
        assert_eq!(hyprlang, "dispatch movetoworkspacesilent 2,address:0x5653");
        let (lua, hyprlang) = both(Command::CloseWindow("5653".into()));
        assert_eq!(lua, "dispatch hl.dsp.window.close({ window = \"address:0x5653\" })");
        assert_eq!(hyprlang, "dispatch closewindow address:0x5653");
        assert_eq!(both(Command::PowerOffMonitors).0, "dispatch hl.dsp.dpms({ action = \"off\" })");
        assert_eq!(both(Command::Quit).1, "dispatch exit");
    }

    #[test]
    fn keyboard_layouts_switch_the_same_way_in_both() {
        let (lua, hyprlang) = both(Command::SetKeyboardLayout(1));
        assert_eq!(
            (lua.as_str(), hyprlang.as_str()),
            ("switchxkblayout current 1", "switchxkblayout current 1")
        );
        assert_eq!(both(Command::NextKeyboardLayout).0, "switchxkblayout current next");
    }

    #[test]
    fn ids_that_arent_hyprlands_never_reach_a_request() {
        let close = Command::CloseWindow("\") os.exit() --".into());
        assert!(request(&close, Syntax::Lua).unwrap_err().starts_with("no such window"));
        let focus = Command::FocusWorkspace("1 })".into());
        assert!(request(&focus, Syntax::Lua).unwrap_err().starts_with("no such workspace"));
    }
}
