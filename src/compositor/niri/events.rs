// Niri's IPC messages (niri-ipc's `Event`, `Workspace`, `Window`), with only the fields Lunebar
// reads. Fields newer than the oldest supported Niri have defaults.
use serde::Deserialize;
use serde_json::Value;

#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct Workspace {
    pub id: u64,
    pub idx: u32,
    pub name: Option<String>,
    pub output: Option<String>,
    #[serde(default)]
    pub is_urgent: bool,
    pub is_active: bool,
    pub is_focused: bool,
}

#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct Window {
    pub id: u64,
    pub title: Option<String>,
    pub app_id: Option<String>,
    pub workspace_id: Option<u64>,
    pub is_focused: bool,
    #[serde(default)]
    pub is_floating: bool,
    #[serde(default)]
    pub is_urgent: bool,
    #[serde(default)]
    pub layout: Layout,
}

#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct Layout {
    /// 1-based column and tile in the column; `None` when floating.
    pub pos_in_scrolling_layout: Option<(u32, u32)>,
}

#[derive(Clone, Debug, Deserialize, PartialEq)]
pub struct KeyboardLayouts {
    pub names: Vec<String>,
    pub current_idx: u32,
}

/// The events Lunebar reads; the rest are skipped.
#[derive(Clone, Debug, Deserialize, PartialEq)]
pub enum Event {
    WorkspacesChanged { workspaces: Vec<Workspace> },
    WorkspaceUrgencyChanged { id: u64, urgent: bool },
    WorkspaceActivated { id: u64, focused: bool },
    WindowsChanged { windows: Vec<Window> },
    WindowOpenedOrChanged { window: Window },
    WindowClosed { id: u64 },
    WindowFocusChanged { id: Option<u64> },
    WindowUrgencyChanged { id: u64, urgent: bool },
    WindowLayoutsChanged { changes: Vec<(u64, Layout)> },
    KeyboardLayoutsChanged { keyboard_layouts: KeyboardLayouts },
    KeyboardLayoutSwitched { idx: u32 },
    OverviewOpenedOrClosed { is_open: bool },
}

const KNOWN: [&str; 12] = [
    "WorkspacesChanged",
    "WorkspaceUrgencyChanged",
    "WorkspaceActivated",
    "WindowsChanged",
    "WindowOpenedOrChanged",
    "WindowClosed",
    "WindowFocusChanged",
    "WindowUrgencyChanged",
    "WindowLayoutsChanged",
    "KeyboardLayoutsChanged",
    "KeyboardLayoutSwitched",
    "OverviewOpenedOrClosed",
];

/// What one line of the socket says: an event Lunebar reads, `None` for anything else (other
/// events, `{"Ok": ...}` replies), or an error for `{"Err": ...}` and malformed lines.
pub fn parse(line: &str) -> Result<Option<Event>, String> {
    let value: Value = serde_json::from_str(line).map_err(|e| format!("bad message: {e}"))?;
    let Some((key, content)) = value.as_object().and_then(|o| o.iter().next()) else {
        return Err(format!("bad message: {line}"));
    };
    match key.as_str() {
        "Err" => Err(content.as_str().unwrap_or("error").to_owned()),
        k if KNOWN.contains(&k) => {
            let key = key.clone();
            Event::deserialize(value).map(Some).map_err(|e| format!("bad {key}: {e}"))
        }
        _ => Ok(None),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn known_events_parse_and_others_are_skipped() {
        let line = r#"{"WindowFocusChanged":{"id":7}}"#;
        assert_eq!(parse(line), Ok(Some(Event::WindowFocusChanged { id: Some(7) })));
        assert_eq!(parse(r#"{"CastsChanged":{"casts":[]}}"#), Ok(None));
        assert_eq!(parse(r#"{"Ok":"Handled"}"#), Ok(None));
    }

    #[test]
    fn errors_and_malformed_lines_are_errors() {
        assert_eq!(parse(r#"{"Err":"no such action"}"#), Err("no such action".to_owned()));
        assert!(parse("not json").is_err());
        assert!(parse(r#"{"WindowClosed":{}}"#).unwrap_err().contains("WindowClosed"));
    }

    #[test]
    fn every_known_name_is_an_event() {
        for name in KNOWN {
            let error = parse(&format!(r#"{{"{name}":{{}}}}"#)).err().unwrap_or_default();
            assert!(!error.contains("unknown variant"), "{name}: {error}");
        }
    }

    #[test]
    fn windows_parse_from_niri_26_04() {
        let line = r#"{"WindowOpenedOrChanged":{"window":{"id":61,"title":"t","app_id":"kitty",
            "pid":2,"workspace_id":1,"is_focused":false,"is_floating":false,"is_urgent":true,
            "layout":{"pos_in_scrolling_layout":[3,1],"tile_size":[1.0,2.0],"window_size":[1,2],
            "tile_pos_in_workspace_view":null,"window_offset_in_tile":[0.0,0.0]},
            "focus_timestamp":{"secs":1,"nanos":2}}}}"#;
        let Ok(Some(Event::WindowOpenedOrChanged { window })) = parse(line) else { panic!() };
        assert_eq!(window.layout.pos_in_scrolling_layout, Some((3, 1)));
        assert!(window.is_urgent);
    }
}
