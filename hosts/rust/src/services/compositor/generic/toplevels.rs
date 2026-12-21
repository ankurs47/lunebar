// Windows from wlr-foreign-toplevel-management. `Toplevels` applies each handle's events and
// commits them on that handle's `done`, as the protocol asks. It knows no workspaces.
use wayland_client::{Connection, Dispatch, Proxy, QueueHandle, event_created_child};
use wayland_protocols_wlr::foreign_toplevel::v1::client::{
    zwlr_foreign_toplevel_handle_v1::{self as handle, ZwlrForeignToplevelHandleV1},
    zwlr_foreign_toplevel_manager_v1::{self as manager, ZwlrForeignToplevelManagerV1},
};

use super::State;
use crate::platform::wayland::u32s;
use crate::services::compositor::items::Window;

const ACTIVATED: u32 = 2;
const FULLSCREEN: u32 = 3;

#[derive(Clone, Debug, Default)]
struct Fields {
    title: String,
    app_id: String,
    outputs: Vec<u32>,
    states: Vec<u32>,
}

#[derive(Debug)]
struct Toplevel {
    handle: u32,
    id: String,
    pending: Fields,
    /// `None` until the first `done`.
    current: Option<Fields>,
}

#[derive(Debug, Default)]
pub struct Toplevels {
    toplevels: Vec<Toplevel>,
    // Ids are Lunebar's: the protocol has none, and handle ids are reused.
    next_id: u64,
}

impl Toplevels {
    pub fn created(&mut self, handle: u32) {
        self.next_id += 1;
        let id = self.next_id.to_string();
        self.toplevels.push(Toplevel { handle, id, pending: Fields::default(), current: None });
    }

    pub fn closed(&mut self, handle: u32) {
        self.toplevels.retain(|t| t.handle != handle);
    }

    pub fn set_title(&mut self, handle: u32, title: String) {
        self.edit(handle, |f| f.title = title);
    }

    pub fn set_app_id(&mut self, handle: u32, app_id: String) {
        self.edit(handle, |f| f.app_id = app_id);
    }

    pub fn set_output(&mut self, handle: u32, output: u32, entered: bool) {
        self.edit(handle, |f| super::toggle(&mut f.outputs, output, entered));
    }

    pub fn set_states(&mut self, handle: u32, states: Vec<u32>) {
        self.edit(handle, |f| f.states = states);
    }

    /// A handle's `done`: its pending changes take effect together.
    pub fn done(&mut self, handle: u32) {
        if let Some(t) = self.toplevels.iter_mut().find(|t| t.handle == handle) {
            t.current = Some(t.pending.clone());
        }
    }

    /// The protocol id of the handle of the window with Lunebar's `id`.
    pub fn handle_of(&self, id: &str) -> Option<u32> {
        self.toplevels.iter().find(|t| t.id == id).map(|t| t.handle)
    }

    /// The windows that have had their first `done`, oldest first.
    pub fn list(&self, connector: impl Fn(u32) -> Option<String>) -> Vec<Window> {
        self.toplevels
            .iter()
            .filter_map(|t| t.current.as_ref().map(|f| (t, f)))
            .map(|(t, f)| Window {
                id: t.id.clone(),
                title: f.title.clone(),
                app_id: f.app_id.clone(),
                output: f.outputs.first().and_then(|&o| connector(o)),
                focused: f.states.contains(&ACTIVATED),
                fullscreen: f.states.contains(&FULLSCREEN),
                ..Window::default()
            })
            .collect()
    }

    fn edit(&mut self, handle: u32, f: impl FnOnce(&mut Fields)) {
        if let Some(t) = self.toplevels.iter_mut().find(|t| t.handle == handle) {
            f(&mut t.pending);
        }
    }
}

impl Dispatch<ZwlrForeignToplevelManagerV1, ()> for State {
    fn event(
        state: &mut Self,
        _: &ZwlrForeignToplevelManagerV1,
        event: manager::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        match event {
            manager::Event::Toplevel { toplevel } => {
                let handle = toplevel.id().protocol_id();
                state.toplevels.created(handle);
                state.toplevel_handles.insert(handle, toplevel);
            }
            manager::Event::Finished => {
                log::warn!(target: "compositor", "the compositor stopped sending windows");
            }
            _ => {}
        }
    }

    event_created_child!(State, ZwlrForeignToplevelManagerV1, [
        manager::EVT_TOPLEVEL_OPCODE => (ZwlrForeignToplevelHandleV1, ()),
    ]);
}

impl Dispatch<ZwlrForeignToplevelHandleV1, ()> for State {
    fn event(
        state: &mut Self,
        proxy: &ZwlrForeignToplevelHandleV1,
        event: handle::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        let id = proxy.id().protocol_id();
        let toplevels = &mut state.toplevels;
        match event {
            handle::Event::Title { title } => toplevels.set_title(id, title),
            handle::Event::AppId { app_id } => toplevels.set_app_id(id, app_id),
            handle::Event::OutputEnter { output } => {
                toplevels.set_output(id, output.id().protocol_id(), true);
            }
            handle::Event::OutputLeave { output } => {
                toplevels.set_output(id, output.id().protocol_id(), false);
            }
            handle::Event::State { state: bytes } => toplevels.set_states(id, u32s(&bytes)),
            handle::Event::Done => {
                toplevels.done(id);
                state.changed = true;
            }
            handle::Event::Closed => {
                toplevels.closed(id);
                state.toplevel_handles.remove(&id);
                proxy.destroy();
                state.changed = true;
            }
            _ => {}
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn connector(output: u32) -> Option<String> {
        Some(format!("OUT-{output}"))
    }

    #[test]
    fn a_window_appears_on_its_first_done() {
        let mut t = Toplevels::default();
        t.created(5);
        t.set_title(5, "Inbox".into());
        t.set_app_id(5, "thunderbird".into());
        t.set_output(5, 10, true);
        assert!(t.list(connector).is_empty());
        t.done(5);
        let list = t.list(connector);
        assert_eq!(list.len(), 1);
        let w = &list[0];
        assert_eq!(
            (w.id.as_str(), w.title.as_str(), w.app_id.as_str()),
            ("1", "Inbox", "thunderbird")
        );
        assert_eq!(w.output.as_deref(), Some("OUT-10"));
        assert_eq!((w.workspace.clone(), w.column), (None, None));
    }

    #[test]
    fn states_and_changes_wait_for_done() {
        let mut t = Toplevels::default();
        t.created(5);
        t.done(5);
        t.set_states(5, vec![ACTIVATED, FULLSCREEN]);
        assert!(!t.list(connector)[0].focused);
        t.done(5);
        let w = &t.list(connector)[0];
        assert!(w.focused && w.fullscreen);
    }

    #[test]
    fn an_id_finds_its_handle_until_the_window_closes() {
        let mut t = Toplevels::default();
        t.created(5);
        t.created(8);
        assert_eq!(
            (t.handle_of("1"), t.handle_of("2"), t.handle_of("3")),
            (Some(5), Some(8), None)
        );
        t.closed(5);
        assert_eq!(t.handle_of("1"), None);
    }

    #[test]
    fn closed_windows_go_and_ids_are_not_reused() {
        let mut t = Toplevels::default();
        t.created(5);
        t.done(5);
        t.closed(5);
        assert!(t.list(connector).is_empty());
        t.created(5);
        t.done(5);
        assert_eq!(t.list(connector)[0].id, "2");
    }
}
