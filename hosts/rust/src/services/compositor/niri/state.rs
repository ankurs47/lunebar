// Niri's state as the event stream builds it: the full lists on connecting, then each change.
use super::events::{self, Event};
use crate::services::compositor::items::{KeyboardLayouts, Window, Workspace};

#[derive(Default)]
pub struct State {
    workspaces: Option<Vec<events::Workspace>>,
    windows: Option<Vec<events::Window>>,
    keyboard_layouts: Option<KeyboardLayouts>,
    overview: Option<bool>,
}

impl State {
    /// The first snapshot is complete: Niri sends each of these once on connecting, in no
    /// promised order. The overview's needs Niri 25.05, the oldest supported.
    pub fn ready(&self) -> bool {
        self.workspaces.is_some()
            && self.windows.is_some()
            && self.keyboard_layouts.is_some()
            && self.overview.is_some()
    }

    pub fn apply(&mut self, event: Event) {
        match event {
            Event::WorkspacesChanged { workspaces } => self.workspaces = Some(workspaces),
            Event::WorkspaceUrgencyChanged { id, urgent } => {
                self.workspace(id).into_iter().for_each(|w| w.is_urgent = urgent);
            }
            Event::WorkspaceActivated { id, focused } => self.activate(id, focused),
            Event::WindowsChanged { windows } => self.windows = Some(windows),
            Event::WindowOpenedOrChanged { window } => self.put(window),
            Event::WindowClosed { id } => {
                self.windows.iter_mut().for_each(|list| list.retain(|w| w.id != id));
            }
            Event::WindowFocusChanged { id } => {
                self.windows.iter_mut().flatten().for_each(|w| w.is_focused = Some(w.id) == id);
            }
            Event::WindowUrgencyChanged { id, urgent } => {
                self.window(id).into_iter().for_each(|w| w.is_urgent = urgent);
            }
            Event::WindowLayoutsChanged { changes } => {
                for (id, layout) in changes {
                    self.window(id).into_iter().for_each(|w| w.layout = layout.clone());
                }
            }
            Event::KeyboardLayoutsChanged { keyboard_layouts } => {
                self.keyboard_layouts = Some(KeyboardLayouts {
                    names: keyboard_layouts.names,
                    current: Some(keyboard_layouts.current_idx as usize),
                });
            }
            Event::KeyboardLayoutSwitched { idx } => {
                self.keyboard_layouts.iter_mut().for_each(|k| k.current = Some(idx as usize));
            }
            Event::OverviewOpenedOrClosed { is_open } => self.overview = Some(is_open),
            Event::Ignored => {}
        }
    }

    /// By output, then index.
    pub fn workspaces(&self) -> Vec<Workspace> {
        let mut list: Vec<_> = self.workspaces.iter().flatten().map(workspace).collect();
        list.sort_by(|a, b| a.output.cmp(&b.output).then(a.index.cmp(&b.index)));
        list
    }

    /// In the order they opened (Niri's ids increase).
    pub fn windows(&self) -> Vec<Window> {
        let mut list: Vec<_> = self.windows.iter().flatten().collect();
        list.sort_by_key(|w| w.id);
        list.into_iter().map(|w| self.window_item(w)).collect()
    }

    pub fn keyboard_layouts(&self) -> KeyboardLayouts {
        self.keyboard_layouts.clone().unwrap_or_default()
    }

    pub fn overview(&self) -> bool {
        self.overview.unwrap_or_default()
    }

    /// The workspace is now active on its output, and focused overall if `focused`.
    fn activate(&mut self, id: u64, focused: bool) {
        let Some(output) = self.workspace(id).map(|w| w.output.clone()) else { return };
        for w in self.workspaces.iter_mut().flatten() {
            if w.output == output {
                w.is_active = w.id == id;
            }
            if focused {
                w.is_focused = w.id == id;
            }
        }
    }

    /// Adds or replaces `window`; a newly focused window unfocuses the rest. Before the window
    /// list it's dropped: the list will hold it.
    fn put(&mut self, window: events::Window) {
        let Some(windows) = self.windows.as_mut() else { return };
        if window.is_focused {
            windows.iter_mut().for_each(|w| w.is_focused = false);
        }
        match windows.iter_mut().find(|w| w.id == window.id) {
            Some(existing) => *existing = window,
            None => windows.push(window),
        }
    }

    fn window_item(&self, w: &events::Window) -> Window {
        let workspace = w.workspace_id.and_then(|id| self.find_workspace(id));
        Window {
            id: w.id.to_string(),
            title: w.title.clone().unwrap_or_default(),
            app_id: w.app_id.clone().unwrap_or_default(),
            workspace: w.workspace_id.map(|id| id.to_string()),
            output: workspace.and_then(|ws| ws.output.clone()),
            focused: w.is_focused,
            urgent: w.is_urgent,
            floating: w.is_floating,
            // Niri's IPC doesn't report fullscreen.
            fullscreen: false,
            column: w.layout.pos_in_scrolling_layout.map(|(column, _)| column),
        }
    }

    fn find_workspace(&self, id: u64) -> Option<&events::Workspace> {
        self.workspaces.iter().flatten().find(|w| w.id == id)
    }

    fn workspace(&mut self, id: u64) -> Option<&mut events::Workspace> {
        self.workspaces.iter_mut().flatten().find(|w| w.id == id)
    }

    fn window(&mut self, id: u64) -> Option<&mut events::Window> {
        self.windows.iter_mut().flatten().find(|w| w.id == id)
    }
}

fn workspace(w: &events::Workspace) -> Workspace {
    Workspace {
        id: w.id.to_string(),
        index: w.idx,
        name: w.name.clone(),
        output: w.output.clone(),
        active: w.is_active,
        focused: w.is_focused,
        urgent: w.is_urgent,
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::services::compositor::niri::events::{Layout, parse};

    fn ws(id: u64, idx: u32, output: &str, active: bool, focused: bool) -> events::Workspace {
        events::Workspace {
            id,
            idx,
            output: Some(output.into()),
            is_active: active,
            is_focused: focused,
            ..events::Workspace::default()
        }
    }

    fn win(id: u64, workspace: u64, focused: bool) -> events::Window {
        events::Window {
            id,
            workspace_id: Some(workspace),
            is_focused: focused,
            ..events::Window::default()
        }
    }

    // Two outputs: A has 1 (active, focused) and 2; B has 3 (active). Windows 5 on 1, 4 on 3.
    fn state() -> State {
        let mut state = State::default();
        state.apply(Event::WorkspacesChanged {
            workspaces: vec![
                ws(3, 1, "B", true, false),
                ws(2, 2, "A", false, false),
                ws(1, 1, "A", true, true),
            ],
        });
        state.apply(Event::WindowsChanged { windows: vec![win(5, 1, true), win(4, 3, false)] });
        state
    }

    fn focused(list: &[Workspace]) -> Vec<&str> {
        list.iter().filter(|w| w.focused).map(|w| w.id.as_str()).collect()
    }

    fn layouts() -> Event {
        let keyboard_layouts = events::KeyboardLayouts { names: vec!["US".into()], current_idx: 0 };
        Event::KeyboardLayoutsChanged { keyboard_layouts }
    }

    #[test]
    fn ready_after_the_whole_snapshot_in_any_order() {
        let mut state = State::default();
        state.apply(Event::WorkspacesChanged { workspaces: vec![] });
        state.apply(Event::WindowsChanged { windows: vec![] });
        assert!(!state.ready());
        state.apply(Event::OverviewOpenedOrClosed { is_open: false });
        assert!(!state.ready());
        state.apply(layouts());
        assert!(state.ready());
    }

    #[test]
    fn changes_before_the_window_list_dont_count_as_it() {
        let mut state = State::default();
        state.apply(Event::WorkspacesChanged { workspaces: vec![] });
        state.apply(layouts());
        state.apply(Event::OverviewOpenedOrClosed { is_open: false });
        state.apply(Event::WindowOpenedOrChanged { window: win(1, 1, true) });
        state.apply(Event::WindowClosed { id: 1 });
        state.apply(Event::WindowFocusChanged { id: None });
        assert!(!state.ready());
    }

    #[test]
    fn workspaces_sort_by_output_then_index() {
        let ids: Vec<_> = state().workspaces().into_iter().map(|w| w.id).collect();
        assert_eq!(ids, ["1", "2", "3"]);
    }

    #[test]
    fn activating_moves_active_on_its_output_and_focus_if_focused() {
        let mut state = state();
        state.apply(Event::WorkspaceActivated { id: 2, focused: false });
        let list = state.workspaces();
        assert_eq!(list.iter().map(|w| w.active).collect::<Vec<_>>(), [false, true, true]);
        assert_eq!(focused(&list), ["1"]);
        state.apply(Event::WorkspaceActivated { id: 3, focused: true });
        assert_eq!(focused(&state.workspaces()), ["3"]);
        state.apply(Event::WorkspaceActivated { id: 99, focused: true });
        assert_eq!(focused(&state.workspaces()), ["3"]);
    }

    #[test]
    fn windows_take_their_workspaces_output_and_sort_by_id() {
        let windows = state().windows();
        assert_eq!(windows.iter().map(|w| w.id.as_str()).collect::<Vec<_>>(), ["4", "5"]);
        assert_eq!(windows[0].output.as_deref(), Some("B"));
        assert_eq!(windows[1].workspace.as_deref(), Some("1"));
    }

    #[test]
    fn a_newly_focused_window_unfocuses_the_rest() {
        let mut state = state();
        state.apply(Event::WindowOpenedOrChanged { window: win(6, 1, true) });
        let focused: Vec<_> = state.windows().into_iter().filter(|w| w.focused).collect();
        assert_eq!(focused.len(), 1);
        assert_eq!(focused[0].id, "6");
        state.apply(Event::WindowOpenedOrChanged { window: win(6, 3, false) });
        assert_eq!(state.windows().len(), 3);
        assert_eq!(state.windows()[2].output.as_deref(), Some("B"));
    }

    #[test]
    fn focus_changes_and_closing() {
        let mut state = state();
        state.apply(Event::WindowFocusChanged { id: Some(4) });
        assert_eq!(state.windows().iter().map(|w| w.focused).collect::<Vec<_>>(), [true, false]);
        state.apply(Event::WindowFocusChanged { id: None });
        assert!(state.windows().iter().all(|w| !w.focused));
        state.apply(Event::WindowClosed { id: 4 });
        assert_eq!(state.windows().len(), 1);
    }

    #[test]
    fn urgency_on_windows_and_workspaces() {
        let mut state = state();
        state.apply(Event::WindowUrgencyChanged { id: 5, urgent: true });
        state.apply(Event::WorkspaceUrgencyChanged { id: 2, urgent: true });
        assert!(state.windows()[1].urgent);
        assert!(state.workspaces()[1].urgent);
    }

    #[test]
    fn layouts_set_columns() {
        let mut state = state();
        let layout = Layout { pos_in_scrolling_layout: Some((3, 1)) };
        state.apply(Event::WindowLayoutsChanged {
            changes: vec![(5, layout), (99, Layout::default())],
        });
        assert_eq!(state.windows().iter().map(|w| w.column).collect::<Vec<_>>(), [None, Some(3)]);
    }

    #[test]
    fn keyboard_layouts_and_overview() {
        let mut state = State::default();
        let line = r#"{"KeyboardLayoutsChanged":{"keyboard_layouts":{"names":["US","DE"],"current_idx":0}}}"#;
        state.apply(parse(line).ok().flatten().expect("an event"));
        assert_eq!(state.keyboard_layouts().current_name(), Some("US"));
        state.apply(Event::KeyboardLayoutSwitched { idx: 1 });
        assert_eq!(state.keyboard_layouts().current_name(), Some("DE"));
        state.apply(Event::OverviewOpenedOrClosed { is_open: true });
        assert!(state.overview());
    }
}
