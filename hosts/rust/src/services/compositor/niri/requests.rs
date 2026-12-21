// Commands as Niri IPC requests (niri-ipc's `Request::Action`), one JSON line each.
use serde_json::{Value, json};

use crate::services::compositor::command::Command;

/// The request line for `command`, or why there is none (an id that isn't Niri's).
pub fn request(command: &Command) -> Result<String, String> {
    Ok(format!("{}\n", json!({ "Action": action(command)? })))
}

fn action(command: &Command) -> Result<Value, String> {
    Ok(match command {
        Command::FocusWorkspace(id) => {
            json!({ "FocusWorkspace": { "reference": { "Id": id_of(id)? } } })
        }
        Command::FocusWindow(id) => json!({ "FocusWindow": { "id": id_of(id)? } }),
        Command::CloseWindow(id) => json!({ "CloseWindow": { "id": id_of(id)? } }),
        // Focus stays where it is: the window is brought, not followed.
        Command::MoveWindow { window, workspace } => json!({ "MoveWindowToWorkspace": {
            "window_id": id_of(window)?,
            "reference": { "Id": id_of(workspace)? },
            "focus": false,
        } }),
        Command::SetKeyboardLayout(index) => {
            let index = u8::try_from(*index).map_err(|_| format!("no layout {index}"))?;
            json!({ "SwitchLayout": { "layout": { "Index": index } } })
        }
        Command::NextKeyboardLayout => json!({ "SwitchLayout": { "layout": "Next" } }),
        Command::ToggleOverview => json!({ "ToggleOverview": {} }),
        Command::PowerOffMonitors => json!({ "PowerOffMonitors": {} }),
        // The bar's quit is already a decision; Niri's own dialog would ask again.
        Command::Quit => json!({ "Quit": { "skip_confirmation": true } }),
    })
}

fn id_of(id: &str) -> Result<u64, String> {
    id.parse().map_err(|_| format!("no such id: {id:?}"))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn commands_become_action_lines() {
        let line = request(&Command::FocusWorkspace("3".into())).expect("a request");
        assert_eq!(line, "{\"Action\":{\"FocusWorkspace\":{\"reference\":{\"Id\":3}}}}\n");
        let line = request(&Command::MoveWindow { window: "7".into(), workspace: "2".into() });
        let value: Value = serde_json::from_str(&line.expect("a request")).expect("JSON");
        let action = &value["Action"]["MoveWindowToWorkspace"];
        assert_eq!(
            (action["window_id"].as_u64(), action["focus"].as_bool()),
            (Some(7), Some(false))
        );
        let line = request(&Command::SetKeyboardLayout(1)).expect("a request");
        assert!(line.contains(r#"{"SwitchLayout":{"layout":{"Index":1}}}"#), "{line}");
    }

    #[test]
    fn ids_that_arent_niris_are_errors() {
        assert_eq!(request(&Command::FocusWindow("x".into())), Err("no such id: \"x\"".into()));
        assert_eq!(request(&Command::SetKeyboardLayout(256)), Err("no layout 256".into()));
    }
}
