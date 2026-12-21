// Sway's replies and events (sway-ipc(7)), with only the fields Lunebar reads, and the snapshot
// made of them.
use serde::Deserialize;
use serde::de::DeserializeOwned;

use super::ipc::{EVENT, Message};
use super::ipc::{
    GET_BINDING_STATE, GET_INPUTS, GET_TREE, GET_WORKSPACES, MODE_EVENT, WINDOW_EVENT,
};

/// The requests a snapshot is made of, in `Snapshot::parse`'s order.
pub const QUERIES: [u32; 4] = [GET_WORKSPACES, GET_TREE, GET_INPUTS, GET_BINDING_STATE];

/// The events the backend subscribes to.
pub const EVENTS: &str = r#"["workspace","window","mode","input","output"]"#;

#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct Workspace {
    pub id: u64,
    pub name: String,
    pub output: String,
    pub focused: bool,
    pub visible: bool,
    pub urgent: bool,
}

/// A node of the layout tree: the root, an output, a workspace, a container or a window.
#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct Node {
    pub id: u64,
    #[serde(rename = "type")]
    pub kind: String,
    pub name: Option<String>,
    /// Set on windows only.
    pub pid: Option<i64>,
    pub app_id: Option<String>,
    pub window_properties: Option<WindowProperties>,
    #[serde(default)]
    pub focused: bool,
    #[serde(default)]
    pub urgent: bool,
    #[serde(default)]
    pub fullscreen_mode: u8,
    #[serde(default)]
    pub nodes: Vec<Node>,
    #[serde(default)]
    pub floating_nodes: Vec<Node>,
}

/// An Xwayland window's X properties.
#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct WindowProperties {
    pub class: Option<String>,
}

#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct Input {
    #[serde(rename = "type")]
    pub kind: String,
    #[serde(default)]
    pub xkb_layout_names: Vec<String>,
    pub xkb_active_layout_index: Option<usize>,
}

#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct BindingState {
    pub name: String,
}

/// What one command of a `RUN_COMMAND` did.
#[derive(Clone, Debug, Deserialize, PartialEq)]
pub struct Outcome {
    pub success: bool,
    pub error: Option<String>,
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct Snapshot {
    pub workspaces: Vec<Workspace>,
    pub tree: Node,
    pub inputs: Vec<Input>,
    pub mode: BindingState,
}

impl Snapshot {
    /// The snapshot from the replies to `QUERIES`, in order.
    pub fn parse(replies: &[String]) -> Result<Self, String> {
        let [workspaces, tree, inputs, mode] = replies else {
            return Err(format!("{} replies for {} queries", replies.len(), QUERIES.len()));
        };
        Ok(Self {
            workspaces: json(workspaces, "workspaces")?,
            tree: json(tree, "tree")?,
            inputs: json(inputs, "inputs")?,
            mode: json(mode, "binding state")?,
        })
    }
}

/// What an event means for the lists.
#[derive(Clone, Debug, PartialEq)]
pub enum Event {
    /// The binding mode changed to this one.
    Mode(String),
    /// A window's title changed.
    Title { id: u64, title: String },
    /// Something else changed: the lists need a new snapshot.
    Changed,
}

#[derive(Deserialize)]
struct ModeChange {
    change: String,
}

#[derive(Deserialize)]
struct WindowChange {
    change: String,
    container: Node,
}

/// The event in `message`; `None` for a reply.
pub fn event(message: &Message) -> Option<Event> {
    match message.kind {
        MODE_EVENT => Some(match json::<ModeChange>(&message.payload, "mode event") {
            Ok(m) => Event::Mode(m.change),
            Err(_) => Event::Changed,
        }),
        WINDOW_EVENT => Some(match json::<WindowChange>(&message.payload, "window event") {
            Ok(w) if w.change == "title" => {
                Event::Title { id: w.container.id, title: w.container.name.unwrap_or_default() }
            }
            _ => Event::Changed,
        }),
        kind if kind & EVENT != 0 => Some(Event::Changed),
        _ => None,
    }
}

/// Whether every command in a `RUN_COMMAND` reply succeeded, or the first error.
pub fn outcome(reply: &str) -> Result<(), String> {
    let outcomes: Vec<Outcome> = json(reply, "command reply")?;
    match outcomes.into_iter().find(|o| !o.success) {
        Some(o) => Err(o.error.unwrap_or_else(|| "failed".to_owned())),
        None => Ok(()),
    }
}

fn json<T: DeserializeOwned>(reply: &str, what: &str) -> Result<T, String> {
    serde_json::from_str(reply).map_err(|e| format!("bad {what}: {e}"))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::services::compositor::sway::ipc::RUN_COMMAND;

    fn message(kind: u32, payload: &str) -> Message {
        Message { kind, payload: payload.to_owned() }
    }

    #[test]
    fn mode_and_title_events_apply_in_place() {
        let mode = message(MODE_EVENT, r#"{"change":"resize","pango_markup":true}"#);
        assert_eq!(event(&mode), Some(Event::Mode("resize".into())));
        let title = r#"{"change":"title","container":{"id":5,"type":"con","name":"vim","pid":1}}"#;
        assert_eq!(
            event(&message(WINDOW_EVENT, title)),
            Some(Event::Title { id: 5, title: "vim".into() })
        );
    }

    #[test]
    fn other_events_need_a_snapshot_and_replies_are_not_events() {
        let focus = r#"{"change":"focus","container":{"id":5,"type":"con"}}"#;
        assert_eq!(event(&message(WINDOW_EVENT, focus)), Some(Event::Changed));
        assert_eq!(event(&message(EVENT, "{}")), Some(Event::Changed));
        assert_eq!(event(&message(RUN_COMMAND, "[]")), None);
    }

    #[test]
    fn a_failed_command_says_why() {
        assert_eq!(outcome(r#"[{"success":true}]"#), Ok(()));
        let failed = r#"[{"success":false,"parse_error":false,"error":"No matching node."}]"#;
        assert_eq!(outcome(failed), Err("No matching node.".into()));
    }
}
