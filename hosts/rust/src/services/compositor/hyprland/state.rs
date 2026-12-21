// Hyprland's state: the last snapshot with the in-place events applied on top, and urgency, which
// only events report.
use std::collections::HashSet;

use super::events::Event;
use super::messages::{self, Snapshot, id};
use crate::services::compositor::items::{KeyboardLayouts, Window, Workspace};

#[derive(Default)]
pub struct State {
    snapshot: Option<Snapshot>,
    /// Urgent windows' ids, until focused or closed. Hyprland can report urgency before the
    /// window's snapshot, so ids without a window are kept.
    urgent: HashSet<String>,
}

impl State {
    pub fn ready(&self) -> bool {
        self.snapshot.is_some()
    }

    pub fn set(&mut self, snapshot: Snapshot) {
        self.snapshot = Some(snapshot);
    }

    /// Applies `event`; `false` if only a new snapshot can show it.
    pub fn apply(&mut self, event: Event) -> bool {
        match event {
            Event::Title { id, title } => {
                if let Some(c) = self.client(&id) {
                    c.title = title;
                }
            }
            Event::Focus(window) => {
                window.iter().for_each(|w| _ = self.urgent.remove(w));
                self.snapshot.iter_mut().for_each(|s| s.active = window.clone());
            }
            Event::Urgent(window) => _ = self.urgent.insert(window),
            Event::Closed(window) => {
                self.urgent.remove(&window);
                let clients = self.snapshot.iter_mut().flat_map(|s| &mut s.clients);
                clients.filter(|c| id(&c.address) == window).for_each(|c| c.mapped = false);
            }
            Event::Submap(name) => self.snapshot.iter_mut().for_each(|s| s.submap = name.clone()),
            Event::Stale => return false,
        }
        // Without a snapshot there's nothing to apply it to: it makes the first one stale.
        self.ready()
    }

    /// By output, then index; special workspaces left out. A workspace's index is its place among
    /// its output's workspaces by id, named ones (negative ids) last.
    pub fn workspaces(&self) -> Vec<Workspace> {
        let Some(s) = &self.snapshot else { return Vec::new() };
        let mut list: Vec<_> = s.workspaces.iter().filter(|w| !w.special()).collect();
        list.sort_by_key(|w| (w.monitor.clone(), w.id < 0, w.id.unsigned_abs()));
        let mut items: Vec<Workspace> = Vec::with_capacity(list.len());
        for w in list {
            let previous = items.last().filter(|p| p.output.as_deref() == Some(&w.monitor));
            let index = previous.map_or(1, |p| p.index + 1);
            items.push(self.workspace_item(s, w, index));
        }
        items
    }

    /// In Hyprland's order; unmapped and hidden windows left out.
    pub fn windows(&self) -> Vec<Window> {
        let Some(s) = &self.snapshot else { return Vec::new() };
        s.clients.iter().filter(|c| c.mapped && !c.hidden).map(|c| self.window_item(s, c)).collect()
    }

    /// The main keyboard's layouts, by the names Hyprland is configured with (`us`, `de`):
    /// Hyprland reports the full name of the active one only.
    pub fn keyboard_layouts(&self) -> KeyboardLayouts {
        let keyboard = self.snapshot.as_ref().and_then(|s| s.keyboard.as_ref());
        let Some(k) = keyboard.filter(|k| !k.layout.is_empty()) else {
            return KeyboardLayouts::default();
        };
        KeyboardLayouts {
            names: k.layout.split(',').map(|n| n.trim().to_owned()).collect(),
            current: k.active_layout_index,
        }
    }

    pub fn submap(&self) -> Option<String> {
        self.snapshot.as_ref().and_then(|s| s.submap.clone())
    }

    fn workspace_item(&self, s: &Snapshot, w: &messages::Workspace, index: u32) -> Workspace {
        let monitor = s.monitors.iter().find(|m| m.name == w.monitor);
        let active = monitor.is_some_and(|m| m.active_workspace.id == w.id);
        Workspace {
            id: w.id.to_string(),
            index,
            // Its number unless it's given a name: what Hyprland users know it by, where the index
            // is only its place among the output's current workspaces.
            name: Some(w.name.clone()),
            output: Some(w.monitor.clone()),
            active,
            focused: active && monitor.is_some_and(|m| m.focused),
            urgent: s.clients.iter().any(|c| c.workspace.id == w.id && self.urgent(c)),
        }
    }

    fn window_item(&self, s: &Snapshot, c: &messages::Client) -> Window {
        let id = id(&c.address);
        Window {
            focused: s.active.as_deref() == Some(id),
            urgent: self.urgent(c),
            id: id.to_owned(),
            title: c.title.clone(),
            app_id: c.class.clone(),
            workspace: Some(c.workspace.id.to_string()),
            output: s.monitors.iter().find(|m| m.id == c.monitor).map(|m| m.name.clone()),
            floating: c.floating,
            fullscreen: c.fullscreen.on(),
            column: None,
        }
    }

    fn urgent(&self, c: &messages::Client) -> bool {
        self.urgent.contains(id(&c.address))
    }

    fn client(&mut self, window: &str) -> Option<&mut messages::Client> {
        let clients = self.snapshot.iter_mut().flat_map(|s| &mut s.clients);
        clients.into_iter().find(|c| id(&c.address) == window)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::services::compositor::hyprland::messages::Snapshot;

    fn state() -> State {
        let mut state = State::default();
        let replies =
            crate::services::compositor::hyprland::tests::SNAPSHOT.map(|(_, r)| r.to_owned());
        state.set(Snapshot::parse(&replies).expect("a snapshot"));
        state
    }

    fn ids<T>(list: &[T], f: impl Fn(&T) -> (&str, bool)) -> Vec<&str> {
        list.iter().map(&f).filter(|(_, on)| *on).map(|(id, _)| id).collect()
    }

    #[test]
    fn nothing_before_the_first_snapshot() {
        let mut state = State::default();
        assert!(!state.apply(Event::Title { id: "1".into(), title: "t".into() }));
        assert!(!state.ready() && state.windows().is_empty() && state.workspaces().is_empty());
        assert_eq!(state.keyboard_layouts(), KeyboardLayouts::default());
    }

    #[test]
    fn workspaces_by_output_with_specials_left_out() {
        let list = state().workspaces();
        let names: Vec<_> =
            list.iter().map(|w| (w.id.as_str(), w.index, w.name.as_deref())).collect();
        // Hyprland's names, so workspace 3 reads "3" though it's second on its output.
        assert_eq!(names, [("1", 1, Some("1")), ("3", 2, Some("3")), ("-1337", 3, Some("web"))]);
        assert_eq!(ids(&list, |w| (&w.id, w.active)), ["1"]);
        assert_eq!(ids(&list, |w| (&w.id, w.focused)), ["1"]);
    }

    #[test]
    fn windows_name_their_workspace_and_output() {
        let list = state().windows();
        assert_eq!(list.len(), 2, "the unmapped one is left out");
        assert_eq!(list[0].id, "5653edaa7970");
        assert_eq!(list[0].app_id, "foot");
        assert_eq!(list[1].workspace.as_deref(), Some("3"));
        assert_eq!(list[1].output.as_deref(), Some("DP-1"));
        assert!(list[1].fullscreen && !list[0].fullscreen);
        assert_eq!(ids(&list, |w| (&w.id, w.focused)), ["5653edaa7970"]);
    }

    #[test]
    fn titles_focus_and_closing_apply_in_place() {
        let mut state = state();
        assert!(state.apply(Event::Title { id: "5653eec7d490".into(), title: "vim".into() }));
        state.apply(Event::Focus(Some("5653eec7d490".into())));
        let list = state.windows();
        assert_eq!(list[1].title, "vim");
        assert_eq!(ids(&list, |w| (&w.id, w.focused)), ["5653eec7d490"]);
        state.apply(Event::Focus(None));
        assert!(state.windows().iter().all(|w| !w.focused));
        state.apply(Event::Closed("5653eec7d490".into()));
        assert_eq!(state.windows().len(), 1);
    }

    #[test]
    fn urgency_lasts_until_focus_and_marks_the_workspace() {
        let mut state = state();
        state.apply(Event::Urgent("5653eec7d490".into()));
        assert!(state.windows()[1].urgent);
        assert_eq!(ids(&state.workspaces(), |w| (&w.id, w.urgent)), ["3"]);
        state.apply(Event::Focus(Some("5653eec7d490".into())));
        assert!(!state.windows()[1].urgent);
        state.apply(Event::Urgent("feed".into()));
        state.apply(Event::Closed("feed".into()));
        assert!(state.urgent.is_empty());
    }

    #[test]
    fn layouts_and_submaps() {
        let mut state = state();
        let layouts = state.keyboard_layouts();
        assert_eq!(layouts.names, ["us", "de"]);
        assert_eq!(layouts.current_name(), Some("de"));
        state.apply(Event::Submap(Some("resize".into())));
        assert_eq!(state.submap().as_deref(), Some("resize"));
        assert!(!state.apply(Event::Stale));
    }
}
