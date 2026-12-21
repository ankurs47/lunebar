// Commands as Sway commands (sway(5)), run with `RUN_COMMAND`.
use crate::services::compositor::command::Command;

/// The Sway command for `command`, or why there is none. `workspace_name` gives the name of a
/// workspace id: Sway's commands name workspaces, not ids.
pub fn request(
    command: &Command,
    workspace_name: impl Fn(&str) -> Option<String>,
) -> Result<String, String> {
    let workspace =
        |id: &str| quoted(&workspace_name(id).ok_or_else(|| format!("no such workspace: {id:?}"))?);
    Ok(match command {
        // Without the flag, `workspace_auto_back_and_forth` would leave the focused one.
        Command::FocusWorkspace(id) => {
            format!("workspace --no-auto-back-and-forth {}", workspace(id)?)
        }
        Command::FocusWindow(id) => format!("[con_id={}] focus", id_of(id)?),
        Command::CloseWindow(id) => format!("[con_id={}] kill", id_of(id)?),
        // Focus stays where it is: the window is brought, not followed.
        Command::MoveWindow { window, workspace: to } => format!(
            "[con_id={}] move --no-auto-back-and-forth container to workspace {}",
            id_of(window)?,
            workspace(to)?
        ),
        Command::SetKeyboardLayout(index) => {
            format!("input type:keyboard xkb_switch_layout {index}")
        }
        Command::NextKeyboardLayout => "input type:keyboard xkb_switch_layout next".to_owned(),
        Command::PowerOffMonitors => "output * power off".to_owned(),
        Command::Quit => "exit".to_owned(),
        Command::ToggleOverview => return Err("sway has no overview".to_owned()),
    })
}

fn id_of(id: &str) -> Result<u64, String> {
    id.parse().map_err(|_| format!("no such id: {id:?}"))
}

// A command argument in quotes. Sway keeps backslashes in a quoted workspace name (checked on
// 1.12), so a name is quoted with the kind of quote it doesn't contain.
fn quoted(argument: &str) -> Result<String, String> {
    match ['"', '\''].into_iter().find(|q| !argument.contains(*q)) {
        Some(quote) => Ok(format!("{quote}{argument}{quote}")),
        None => Err(format!("can't name workspace {argument:?} in a sway command")),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn names(id: &str) -> Option<String> {
        let names = [("4", "2: web"), ("5", "say \"hi\""), ("6", "it's \"x\"")];
        names.iter().find(|(i, _)| *i == id).map(|(_, n)| (*n).to_owned())
    }

    #[test]
    fn workspaces_are_named_and_quoted() {
        let focus = request(&Command::FocusWorkspace("4".into()), names);
        assert_eq!(focus.as_deref(), Ok(r#"workspace --no-auto-back-and-forth "2: web""#));
        let bring = Command::MoveWindow { window: "7".into(), workspace: "4".into() };
        assert_eq!(
            request(&bring, names).as_deref(),
            Ok(r#"[con_id=7] move --no-auto-back-and-forth container to workspace "2: web""#)
        );
    }

    #[test]
    fn a_name_with_double_quotes_goes_in_single_ones() {
        let focus = request(&Command::FocusWorkspace("5".into()), names);
        assert_eq!(focus.as_deref(), Ok(r#"workspace --no-auto-back-and-forth 'say "hi"'"#));
        let both = request(&Command::FocusWorkspace("6".into()), names);
        assert_eq!(both, Err(r#"can't name workspace "it's \"x\"" in a sway command"#.into()));
    }

    #[test]
    fn windows_by_con_id() {
        assert_eq!(
            request(&Command::CloseWindow("7".into()), names).as_deref(),
            Ok("[con_id=7] kill")
        );
        let layout = request(&Command::SetKeyboardLayout(1), names);
        assert_eq!(layout.as_deref(), Ok("input type:keyboard xkb_switch_layout 1"));
    }

    #[test]
    fn unknown_ids_are_errors() {
        let focus = request(&Command::FocusWorkspace("9".into()), names);
        assert_eq!(focus, Err("no such workspace: \"9\"".into()));
        let close = request(&Command::FocusWindow("x] kill; [".into()), names);
        assert_eq!(close, Err("no such id: \"x] kill; [\"".into()));
    }
}
