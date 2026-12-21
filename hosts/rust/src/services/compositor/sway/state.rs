// The lists as Sway's last snapshot and the in-place events since give them.
use std::collections::HashMap;

use super::messages::{Event, Node, Snapshot};
use crate::services::compositor::items::{KeyboardLayouts, Window, Workspace};

#[derive(Default)]
pub struct State {
    snapshot: Option<Snapshot>,
}

impl State {
    pub fn set(&mut self, snapshot: Snapshot) {
        self.snapshot = Some(snapshot);
    }

    /// Applies `event` if it can be applied in place; `false` if a new snapshot is needed.
    pub fn apply(&mut self, event: Event) -> bool {
        let Some(snapshot) = self.snapshot.as_mut() else { return false };
        match event {
            Event::Mode(name) => snapshot.mode.name = name,
            Event::Title { id, title } => match find(&mut snapshot.tree, id) {
                Some(node) => node.name = Some(title),
                None => return false,
            },
            Event::Changed => return false,
        }
        true
    }

    /// The workspaces in Sway's order (by output, then position), numbered on their output.
    pub fn workspaces(&self) -> Vec<Workspace> {
        let Some(snapshot) = &self.snapshot else { return Vec::new() };
        let mut counts: HashMap<&str, u32> = HashMap::new();
        let mut index = |output| {
            let n = counts.entry(output).or_default();
            *n += 1;
            *n
        };
        snapshot
            .workspaces
            .iter()
            .map(|w| Workspace {
                id: w.id.to_string(),
                index: index(w.output.as_str()),
                name: Some(w.name.clone()),
                output: Some(w.output.clone()),
                active: w.visible,
                focused: w.focused,
                urgent: w.urgent,
            })
            .collect()
    }

    /// The windows in tree order; the scratchpad's are left out.
    pub fn windows(&self) -> Vec<Window> {
        let Some(snapshot) = &self.snapshot else { return Vec::new() };
        let mut windows = Vec::new();
        let outputs = snapshot.tree.nodes.iter();
        for output in outputs.filter(|o| o.kind == "output" && o.name.as_deref() != Some("__i3")) {
            for workspace in output.nodes.iter().filter(|w| w.kind == "workspace") {
                let place = Place { output, workspace };
                workspace.nodes.iter().for_each(|n| place.collect(n, false, &mut windows));
                workspace.floating_nodes.iter().for_each(|n| place.collect(n, true, &mut windows));
            }
        }
        windows
    }

    /// The first keyboard's layouts, by the names Sway gives them (`English (US)`).
    pub fn keyboard_layouts(&self) -> KeyboardLayouts {
        let Some(snapshot) = &self.snapshot else { return KeyboardLayouts::default() };
        let keyboard =
            snapshot.inputs.iter().find(|i| i.kind == "keyboard" && !i.xkb_layout_names.is_empty());
        keyboard.map_or_else(KeyboardLayouts::default, |k| KeyboardLayouts {
            names: k.xkb_layout_names.clone(),
            current: k.xkb_active_layout_index,
        })
    }

    /// The binding mode; `None` for the default one.
    pub fn mode(&self) -> Option<String> {
        let mode = &self.snapshot.as_ref()?.mode.name;
        (mode != "default").then(|| mode.clone())
    }

    /// The workspace `id`'s name, which Sway's commands take.
    pub fn workspace_name(&self, id: &str) -> Option<String> {
        let snapshot = self.snapshot.as_ref()?;
        snapshot.workspaces.iter().find(|w| w.id.to_string() == id).map(|w| w.name.clone())
    }
}

// Where the windows being collected are.
struct Place<'a> {
    output: &'a Node,
    workspace: &'a Node,
}

impl Place<'_> {
    // The windows under `node`; anything under a floating container floats.
    fn collect(&self, node: &Node, floating: bool, windows: &mut Vec<Window>) {
        if node.pid.is_some() {
            return windows.push(self.window(node, floating));
        }
        node.nodes.iter().for_each(|n| self.collect(n, floating, windows));
        node.floating_nodes.iter().for_each(|n| self.collect(n, true, windows));
    }

    fn window(&self, node: &Node, floating: bool) -> Window {
        let class = node.window_properties.as_ref().and_then(|p| p.class.clone());
        Window {
            id: node.id.to_string(),
            title: node.name.clone().unwrap_or_default(),
            app_id: node.app_id.clone().or(class).unwrap_or_default(),
            workspace: Some(self.workspace.id.to_string()),
            output: self.output.name.clone(),
            focused: node.focused,
            urgent: node.urgent,
            floating,
            fullscreen: node.fullscreen_mode != 0,
            column: None,
        }
    }
}

fn find(node: &mut Node, id: u64) -> Option<&mut Node> {
    if node.id == id {
        return Some(node);
    }
    let children = node.nodes.iter_mut().chain(node.floating_nodes.iter_mut());
    children.into_iter().find_map(|n| find(n, id))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::services::compositor::sway::tests::snapshot;

    fn state() -> State {
        let mut state = State::default();
        state.set(snapshot());
        state
    }

    #[test]
    fn workspaces_are_numbered_on_their_output() {
        let workspaces = state().workspaces();
        let seen: Vec<_> = workspaces
            .iter()
            .map(|w| (w.id.as_str(), w.index, w.output.as_deref(), w.active, w.focused))
            .collect();
        assert_eq!(
            seen,
            [
                ("4", 1, Some("HEADLESS-1"), true, true),
                ("6", 2, Some("HEADLESS-1"), false, false),
                ("9", 1, Some("HEADLESS-2"), true, false),
            ]
        );
        assert!(workspaces[1].urgent);
    }

    #[test]
    fn windows_come_from_the_tree_without_the_scratchpad() {
        let windows = state().windows();
        let ids: Vec<_> = windows.iter().map(|w| w.id.as_str()).collect();
        assert_eq!(ids, ["5", "8", "11"]);
        let foot = &windows[0];
        assert_eq!((foot.app_id.as_str(), foot.title.as_str()), ("foot", "foot"));
        assert_eq!(
            (foot.workspace.as_deref(), foot.output.as_deref()),
            (Some("4"), Some("HEADLESS-1"))
        );
        assert!(foot.focused && !foot.floating);
        // An Xwayland window is known by its class; a floating one floats.
        assert_eq!(windows[1].app_id, "Gimp");
        assert!(windows[1].floating && windows[1].fullscreen);
        assert!(windows[2].urgent);
    }

    #[test]
    fn layouts_and_mode() {
        let state = state();
        assert_eq!(state.keyboard_layouts().current_name(), Some("German"));
        assert_eq!(state.mode(), None);
        assert_eq!(state.workspace_name("9").as_deref(), Some("web"));
    }

    #[test]
    fn titles_and_modes_apply_in_place() {
        let mut state = state();
        assert!(state.apply(Event::Title { id: 8, title: "new".into() }));
        assert_eq!(state.windows()[1].title, "new");
        assert!(state.apply(Event::Mode("resize".into())));
        assert_eq!(state.mode().as_deref(), Some("resize"));
        assert!(!state.apply(Event::Title { id: 99, title: "gone".into() }));
        assert!(!state.apply(Event::Changed));
        assert!(!State::default().apply(Event::Mode("resize".into())));
    }
}
