// Niri's IPC messages (niri-ipc's `Event`, `Workspace`, `Window`), with only the fields Lunebar
// reads. Fields newer than the oldest supported Niri have defaults.
use super::line::Line;
use serde::Deserialize;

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
    WorkspacesChanged {
        workspaces: Vec<Workspace>,
    },
    WorkspaceUrgencyChanged {
        id: u64,
        urgent: bool,
    },
    WorkspaceActivated {
        id: u64,
        focused: bool,
    },
    WindowsChanged {
        windows: Vec<Window>,
    },
    WindowOpenedOrChanged {
        window: Window,
    },
    WindowClosed {
        id: u64,
    },
    WindowFocusChanged {
        id: Option<u64>,
    },
    WindowUrgencyChanged {
        id: u64,
        urgent: bool,
    },
    WindowLayoutsChanged {
        changes: Vec<(u64, Layout)>,
    },
    KeyboardLayoutsChanged {
        keyboard_layouts: KeyboardLayouts,
    },
    KeyboardLayoutSwitched {
        idx: u32,
    },
    OverviewOpenedOrClosed {
        is_open: bool,
    },
    /// Any other name: only `line::Line` makes one, and `parse` never returns it.
    #[serde(other)]
    Ignored,
}

/// What one line of the socket says: an event Lunebar reads, `None` for anything else (other
/// events, `{"Ok": ...}` replies), or an error for `{"Err": ...}` and malformed lines.
pub fn parse(line: &str) -> Result<Option<Event>, String> {
    // A line that is JSON but not an event says what is wrong with it; others are just bad.
    let bad = |e: serde_json::Error| {
        if e.is_data() { e.to_string() } else { format!("bad message: {e}") }
    };
    match serde_json::from_str(line).map_err(bad)? {
        Line::Event(event) => Ok(Some(event)),
        Line::Error(message) => Err(message),
        Line::Ignored => Ok(None),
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
    fn a_malformed_event_names_itself_and_an_unknown_ones_content_is_skipped() {
        for name in ["WorkspacesChanged", "WindowClosed", "OverviewOpenedOrClosed"] {
            let error = parse(&format!(r#"{{"{name}":{{"bad":1}}}}"#)).unwrap_err();
            assert!(error.starts_with(&format!("bad {name}: ")), "{error}");
        }
        // One name and one position, whatever the nesting.
        assert_eq!(
            parse(r#"{"WindowClosed":{}}"#).unwrap_err(),
            "bad WindowClosed: missing field `id` at line 1 column 18"
        );
        let unknown = r#"{"ConfigLoaded":{"failed":false,"list":[1,{"a":null}]},"Extra":3}"#;
        assert_eq!(parse(unknown), Ok(None));
        assert_eq!(parse("{}").unwrap_err(), "an object with no key at line 1 column 2");
        assert!(parse(r#"{"Err":3}"#).is_err());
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
