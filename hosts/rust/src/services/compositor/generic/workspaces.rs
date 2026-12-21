// Workspaces from ext-workspace-v1. `Workspaces` applies the protocol's events, keyed by each
// handle's protocol id, and commits them on the manager's `done`, as the protocol asks.
use wayland_client::{Connection, Dispatch, Proxy, QueueHandle, WEnum, event_created_child};
use wayland_protocols::ext::workspace::v1::client::{
    ext_workspace_group_handle_v1::{self as group, ExtWorkspaceGroupHandleV1},
    ext_workspace_handle_v1::{self as handle, ExtWorkspaceHandleV1},
    ext_workspace_manager_v1::{self as manager, ExtWorkspaceManagerV1},
};

use super::{State, toggle};
use crate::platform::wayland::u32s;
use crate::services::compositor::items::Workspace;

const ACTIVE: u32 = handle::State::Active.bits();
const URGENT: u32 = handle::State::Urgent.bits();
const HIDDEN: u32 = handle::State::Hidden.bits();

#[derive(Clone, Debug, Default)]
struct Group {
    handle: u32,
    outputs: Vec<u32>,
    workspaces: Vec<u32>,
}

#[derive(Clone, Debug, Default)]
struct Raw {
    handle: u32,
    id: Option<String>,
    name: String,
    coordinates: Vec<u32>,
    state: u32,
}

#[derive(Clone, Debug, Default)]
struct Snapshot {
    groups: Vec<Group>,
    workspaces: Vec<Raw>,
}

#[derive(Debug, Default)]
pub struct Workspaces {
    pending: Snapshot,
    current: Snapshot,
}

impl Workspaces {
    pub fn group_created(&mut self, handle: u32) {
        self.pending.groups.push(Group { handle, ..Group::default() });
    }

    pub fn group_removed(&mut self, handle: u32) {
        self.pending.groups.retain(|g| g.handle != handle);
    }

    pub fn group_output(&mut self, handle: u32, output: u32, entered: bool) {
        if let Some(group) = self.pending.groups.iter_mut().find(|g| g.handle == handle) {
            toggle(&mut group.outputs, output, entered);
        }
    }

    pub fn group_workspace(&mut self, handle: u32, workspace: u32, entered: bool) {
        if let Some(group) = self.pending.groups.iter_mut().find(|g| g.handle == handle) {
            toggle(&mut group.workspaces, workspace, entered);
        }
    }

    pub fn created(&mut self, handle: u32) {
        self.pending.workspaces.push(Raw { handle, ..Raw::default() });
    }

    pub fn removed(&mut self, handle: u32) {
        self.pending.workspaces.retain(|w| w.handle != handle);
        for group in &mut self.pending.groups {
            group.workspaces.retain(|&w| w != handle);
        }
    }

    pub fn set_id(&mut self, handle: u32, id: String) {
        self.edit(handle, |w| w.id = Some(id));
    }

    pub fn set_name(&mut self, handle: u32, name: String) {
        self.edit(handle, |w| w.name = name);
    }

    pub fn set_coordinates(&mut self, handle: u32, coordinates: Vec<u32>) {
        self.edit(handle, |w| w.coordinates = coordinates);
    }

    pub fn set_state(&mut self, handle: u32, state: u32) {
        self.edit(handle, |w| w.state = state);
    }

    /// The manager's `done`: the pending changes take effect together.
    pub fn done(&mut self) {
        self.current = self.pending.clone();
    }

    /// The protocol id of the handle of the workspace with this `id`.
    pub fn handle_of(&self, id: &str) -> Option<u32> {
        self.current.workspaces.iter().find(|w| id_of(w) == id).map(|w| w.handle)
    }

    /// The committed workspaces, by output, then position; hidden ones left out. `connector`
    /// names an output by its `wl_output`'s protocol id.
    pub fn list(&self, connector: impl Fn(u32) -> Option<String>) -> Vec<Workspace> {
        let grouped: Vec<u32> =
            self.current.groups.iter().flat_map(|g| g.workspaces.iter().copied()).collect();
        let ungrouped: Vec<u32> = self
            .current
            .workspaces
            .iter()
            .map(|w| w.handle)
            .filter(|h| !grouped.contains(h))
            .collect();
        let groups =
            self.current.groups.iter().map(|g| {
                (g.outputs.first().and_then(|&o| connector(o)), self.in_order(&g.workspaces))
            });
        groups
            .chain(std::iter::once((None, self.in_order(&ungrouped))))
            .flat_map(|(output, raws)| {
                raws.into_iter().zip(1..).map(move |(raw, index)| describe(raw, index, &output))
            })
            .collect()
    }

    // The visible workspaces among `handles`, by coordinates, else in the order they were created.
    fn in_order(&self, handles: &[u32]) -> Vec<&Raw> {
        let mut raws: Vec<&Raw> = self
            .current
            .workspaces
            .iter()
            .filter(|w| handles.contains(&w.handle) && w.state & HIDDEN == 0)
            .collect();
        raws.sort_by(|a, b| a.coordinates.cmp(&b.coordinates));
        raws
    }

    fn edit(&mut self, handle: u32, f: impl FnOnce(&mut Raw)) {
        if let Some(workspace) = self.pending.workspaces.iter_mut().find(|w| w.handle == handle) {
            f(workspace);
        }
    }
}

// The protocol's id if it gives one, else the handle's.
fn id_of(raw: &Raw) -> String {
    raw.id.clone().unwrap_or_else(|| raw.handle.to_string())
}

fn describe(raw: &Raw, index: u32, output: &Option<String>) -> Workspace {
    Workspace {
        id: id_of(raw),
        index,
        name: Some(raw.name.clone()).filter(|n| !n.is_empty()),
        output: output.clone(),
        active: raw.state & ACTIVE != 0,
        focused: false,
        urgent: raw.state & URGENT != 0,
    }
}

impl Dispatch<ExtWorkspaceManagerV1, ()> for State {
    fn event(
        state: &mut Self,
        _: &ExtWorkspaceManagerV1,
        event: manager::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        match event {
            manager::Event::WorkspaceGroup { workspace_group } => {
                state.workspaces.group_created(workspace_group.id().protocol_id());
            }
            manager::Event::Workspace { workspace } => {
                let handle = workspace.id().protocol_id();
                state.workspaces.created(handle);
                state.workspace_handles.insert(handle, workspace);
            }
            manager::Event::Done => {
                state.workspaces.done();
                state.changed = true;
            }
            manager::Event::Finished => {
                log::warn!(target: "compositor", "the compositor stopped sending workspaces");
            }
            _ => {}
        }
    }

    event_created_child!(State, ExtWorkspaceManagerV1, [
        manager::EVT_WORKSPACE_GROUP_OPCODE => (ExtWorkspaceGroupHandleV1, ()),
        manager::EVT_WORKSPACE_OPCODE => (ExtWorkspaceHandleV1, ()),
    ]);
}

impl Dispatch<ExtWorkspaceGroupHandleV1, ()> for State {
    fn event(
        state: &mut Self,
        proxy: &ExtWorkspaceGroupHandleV1,
        event: group::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        let id = proxy.id().protocol_id();
        let workspaces = &mut state.workspaces;
        match event {
            group::Event::OutputEnter { output } => {
                workspaces.group_output(id, output.id().protocol_id(), true);
            }
            group::Event::OutputLeave { output } => {
                workspaces.group_output(id, output.id().protocol_id(), false);
            }
            group::Event::WorkspaceEnter { workspace } => {
                workspaces.group_workspace(id, workspace.id().protocol_id(), true);
            }
            group::Event::WorkspaceLeave { workspace } => {
                workspaces.group_workspace(id, workspace.id().protocol_id(), false);
            }
            group::Event::Removed => {
                workspaces.group_removed(id);
                proxy.destroy();
            }
            _ => {}
        }
    }
}

impl Dispatch<ExtWorkspaceHandleV1, ()> for State {
    fn event(
        state: &mut Self,
        proxy: &ExtWorkspaceHandleV1,
        event: handle::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        let id = proxy.id().protocol_id();
        let workspaces = &mut state.workspaces;
        match event {
            handle::Event::Id { id: name } => workspaces.set_id(id, name),
            handle::Event::Name { name } => workspaces.set_name(id, name),
            handle::Event::Coordinates { coordinates } => {
                workspaces.set_coordinates(id, u32s(&coordinates));
            }
            // Bits newer than this binding arrive as `Unknown`; the known ones still count.
            handle::Event::State { state } => {
                let bits = match state {
                    WEnum::Value(flags) => flags.bits(),
                    WEnum::Unknown(bits) => bits,
                };
                workspaces.set_state(id, bits);
            }
            handle::Event::Removed => {
                workspaces.removed(id);
                state.workspace_handles.remove(&id);
                proxy.destroy();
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

    // Two outputs (ids 10, 11), each with a group (1, 2); workspaces 3..=5.
    fn two_outputs() -> Workspaces {
        let mut ws = Workspaces::default();
        for (group, output) in [(1, 10), (2, 11)] {
            ws.group_created(group);
            ws.group_output(group, output, true);
        }
        for (handle, name, group) in [(3, "web", 1), (4, "code", 2), (5, "chat", 1)] {
            ws.created(handle);
            ws.set_name(handle, name.into());
            ws.group_workspace(group, handle, true);
        }
        ws.set_state(3, ACTIVE);
        ws.done();
        ws
    }

    #[test]
    fn an_id_finds_its_handle_by_the_protocols_id_else_the_handles() {
        let mut ws = two_outputs();
        ws.set_id(4, "dev".into());
        ws.done();
        assert_eq!(ws.handle_of("dev"), Some(4));
        assert_eq!(ws.handle_of("3"), Some(3), "no protocol id: the handle's");
        assert_eq!(ws.handle_of("4"), None);
    }

    fn names(list: &[Workspace]) -> Vec<(String, u32, String)> {
        list.iter()
            .map(|w| {
                (w.name.clone().unwrap_or_default(), w.index, w.output.clone().unwrap_or_default())
            })
            .collect()
    }

    #[test]
    fn lists_by_output_then_position() {
        let list = two_outputs().list(connector);
        assert_eq!(
            names(&list),
            [("web", 1, "OUT-10"), ("chat", 2, "OUT-10"), ("code", 1, "OUT-11")]
                .map(|(n, i, o)| (n.to_owned(), i, o.to_owned()))
        );
        assert!(list[0].active && !list[1].active);
        assert_eq!(list[0].id, "3", "the handle stands in for a missing id");
    }

    #[test]
    fn changes_wait_for_done() {
        let mut ws = two_outputs();
        ws.set_name(3, "mail".into());
        ws.removed(4);
        assert_eq!(ws.list(connector).len(), 3);
        assert_eq!(ws.list(connector)[0].name.as_deref(), Some("web"));
        ws.done();
        let list = ws.list(connector);
        assert_eq!(list.len(), 2);
        assert_eq!(list[0].name.as_deref(), Some("mail"));
    }

    #[test]
    fn coordinates_order_and_hidden_hide() {
        let mut ws = two_outputs();
        ws.set_coordinates(3, vec![2]);
        ws.set_coordinates(5, vec![1]);
        ws.set_state(4, HIDDEN);
        ws.done();
        let list = ws.list(connector);
        assert_eq!(names(&list).len(), 2);
        assert_eq!(list[0].name.as_deref(), Some("chat"));
        assert_eq!(list[1].index, 2);
    }

    #[test]
    fn ids_names_urgent_and_ungrouped() {
        let mut ws = Workspaces::default();
        ws.created(7);
        ws.set_id(7, "ws-a".into());
        ws.set_state(7, URGENT);
        ws.done();
        let list = ws.list(connector);
        assert_eq!(list.len(), 1);
        assert_eq!(list[0].id, "ws-a");
        assert_eq!((list[0].name.clone(), list[0].output.clone()), (None, None));
        assert!(list[0].urgent);
    }
}
