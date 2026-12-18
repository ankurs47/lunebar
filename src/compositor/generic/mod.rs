// The generic backend (capabilities.md): Wayland protocols only, for any compositor without an
// IPC backend. Workspaces from ext-workspace-v1, windows from wlr-foreign-toplevel-management,
// both on GDK's connection.
mod toplevels;
mod workspaces;

use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::{Rc, Weak};

use futures_util::future::LocalBoxFuture;
use gtk::prelude::*;
use wayland_client::protocol::wl_registry::WlRegistry;
use wayland_client::{Connection, Proxy, QueueHandle};
use wayland_protocols::ext::workspace::v1::client::ext_workspace_manager_v1::ExtWorkspaceManagerV1;
use wayland_protocols_wlr::foreign_toplevel::v1::client::zwlr_foreign_toplevel_manager_v1::ZwlrForeignToplevelManagerV1;

use super::backend::Backend;
use super::caps::{Cap, Caps};
use super::command::Command;
use super::items::{Items, Window, Workspace};
use crate::wayland::{Globals, Pump, Synced, probe};
use toplevels::Toplevels;
use workspaces::Workspaces;

const WORKSPACES: &str = "ext_workspace_manager_v1";
const TOPLEVELS: &str = "zwlr_foreign_toplevel_manager_v1";

/// What the generic backend reports from the globals `globals` lists. It runs no commands, so none
/// of the capabilities that are only commands (`power_off_monitors`) are among them.
fn caps_from(globals: &Globals) -> Caps {
    let pairs = [
        (Cap::Workspaces, globals.has(WORKSPACES)),
        (Cap::Windows, globals.has(TOPLEVELS)),
        (Cap::Fullscreen, globals.has(TOPLEVELS)),
        (Cap::Blur, globals.has("ext_background_effect_manager_v1")),
        (
            Cap::WindowCapture,
            globals.has("ext_image_copy_capture_manager_v1")
                && globals.has("ext_foreign_toplevel_image_capture_source_manager_v1"),
        ),
        (Cap::StayAwake, globals.has("zwp_idle_inhibit_manager_v1")),
    ];
    pairs.into_iter().filter(|(_, has)| *has).fold(Caps::default(), |caps, (c, _)| caps.with(c))
}

/// The state the generic queue's events are dispatched to.
#[derive(Default)]
pub struct State {
    workspaces: Workspaces,
    toplevels: Toplevels,
    /// A `done` committed changes since the lists were last taken.
    changed: bool,
}

impl State {
    fn take_changes(&mut self) -> Option<(Vec<Workspace>, Vec<Window>)> {
        if !std::mem::take(&mut self.changed) {
            return None;
        }
        let connectors = connectors();
        let by_output = |output| connectors.get(&output).cloned();
        let windows = self.toplevels.list(by_output);
        let mut workspaces = self.workspaces.list(by_output);
        mark_focused(&mut workspaces, &windows);
        Some((workspaces, windows))
    }
}

/// ext-workspace has no focus: the focused workspace is the active one on the focused window's
/// output, or, without a focused window on a known output, the only active one.
fn mark_focused(workspaces: &mut [Workspace], windows: &[Window]) {
    let output = windows.iter().find(|w| w.focused).and_then(|w| w.output.clone());
    let only_active = workspaces.iter().filter(|w| w.active).count() == 1;
    for workspace in workspaces.iter_mut().filter(|w| w.active) {
        workspace.focused = match &output {
            Some(output) => workspace.output.as_ref() == Some(output),
            None => only_active,
        };
    }
}

/// `item` in `list` (last) when `present`, else not in it.
fn toggle(list: &mut Vec<u32>, item: u32, present: bool) {
    list.retain(|&i| i != item);
    if present {
        list.push(item);
    }
}

/// The connector name of each `wl_output`, by protocol id, from GDK's monitors.
fn connectors() -> HashMap<u32, String> {
    let Some(display) = gtk::gdk::Display::default() else { return HashMap::new() };
    let monitors = display.monitors();
    monitors
        .iter::<gtk::gdk::Monitor>()
        .filter_map(|m| m.ok().and_downcast::<gdk_wayland::WaylandMonitor>())
        .filter_map(|m| Some((m.wl_output()?.id().protocol_id(), m.connector()?.into())))
        .collect()
}

#[derive(Default)]
pub struct Generic {
    pump: RefCell<Option<Pump<State>>>,
    items: RefCell<Weak<Items>>,
}

impl Backend for Generic {
    fn name(&self) -> &'static str {
        "generic"
    }

    fn start<'a>(
        &'a self,
        wayland: &'a Connection,
        items: &Rc<Items>,
    ) -> LocalBoxFuture<'a, Result<Caps, String>> {
        let items = Rc::downgrade(items);
        *self.items.borrow_mut() = items.clone();
        Box::pin(async move {
            let pump = Pump::new(wayland, State::default(), State::take_changes, {
                move |(workspaces, windows)| publish(&items, workspaces, windows)
            });
            let (registry, globals) = probe(&pump).await?;
            let synced = pump.with(|_, handle| {
                bind(&registry, &globals, handle);
                Synced::request(wayland, handle)
            });
            synced.await.map_err(|_| "the first snapshot was dropped".to_owned())?;
            *self.pump.borrow_mut() = Some(pump);
            Ok(caps_from(&globals))
        })
    }

    // The lists name outputs by connector, which GDK may learn after the protocol named them.
    fn outputs_changed(&self) {
        let lists = self.pump.borrow().as_ref().and_then(|pump| {
            pump.with(|state, _| {
                state.changed = true;
                state.take_changes()
            })
        });
        if let Some((workspaces, windows)) = lists {
            publish(&self.items.borrow(), workspaces, windows);
        }
    }

    // The protocols it binds only report: it has no way to act on the compositor.
    fn run(&self, command: Command) -> Result<(), String> {
        Err(format!("{} isn't supported without a compositor backend", command.name()))
    }

    fn stop(&self) {
        self.pump.borrow_mut().take();
    }
}

// Binds the managers the compositor offers; each sends its current state, then changes.
fn bind(registry: &WlRegistry, globals: &Globals, handle: &QueueHandle<State>) {
    if let Some(g) = globals.find(WORKSPACES) {
        registry.bind::<ExtWorkspaceManagerV1, _, _>(g.name, 1, handle, ());
    }
    if let Some(g) = globals.find(TOPLEVELS) {
        registry.bind::<ZwlrForeignToplevelManagerV1, _, _>(g.name, g.version.min(3), handle, ());
    }
}

fn publish(items: &Weak<Items>, workspaces: Vec<Workspace>, windows: Vec<Window>) {
    let Some(items) = items.upgrade() else { return };
    log::debug!(
        target: "compositor",
        "{} workspaces, {} windows",
        workspaces.len(),
        windows.len()
    );
    items.set_workspaces(workspaces);
    items.set_windows(windows);
    items.changed();
}

crate::delegate_probe!(State);

#[cfg(test)]
mod tests {
    use super::*;
    use crate::wayland::Global;

    fn globals(names: &[&str]) -> Globals {
        Globals(
            names
                .iter()
                .zip(1..)
                .map(|(n, name)| Global { name, interface: (*n).to_owned(), version: 1 })
                .collect(),
        )
    }

    #[test]
    fn caps_follow_the_globals() {
        assert_eq!(caps_from(&globals(&["wl_compositor"])), Caps::default());
        let sway = caps_from(&globals(&[
            WORKSPACES,
            TOPLEVELS,
            "zwlr_output_power_manager_v1",
            "ext_image_copy_capture_manager_v1",
            "ext_foreign_toplevel_image_capture_source_manager_v1",
        ]));
        let expected = [Cap::Workspaces, Cap::Windows, Cap::Fullscreen, Cap::WindowCapture];
        // The output-power global alone gives nothing: generic can't send the command.
        assert_eq!(sway, Caps::of(&expected));
        let capture_alone = caps_from(&globals(&["ext_image_copy_capture_manager_v1"]));
        assert!(!capture_alone.has(Cap::WindowCapture));
    }

    #[test]
    fn commands_are_errors_not_silent() {
        let error = Generic::default().run(Command::FocusWindow("1".into()));
        assert_eq!(error, Err("focus isn't supported without a compositor backend".to_owned()));
    }

    fn workspace(output: &str, active: bool) -> Workspace {
        Workspace { output: Some(output.into()), active, ..Workspace::default() }
    }

    #[test]
    fn focus_follows_the_focused_windows_output() {
        let mut ws = [workspace("A", true), workspace("B", true), workspace("B", false)];
        let window = Window { output: Some("B".into()), focused: true, ..Window::default() };
        mark_focused(&mut ws, &[window]);
        assert_eq!(ws.map(|w| w.focused), [false, true, false]);
    }

    #[test]
    fn without_a_focused_window_only_a_lone_active_workspace_is_focused() {
        let mut one = [workspace("A", true), workspace("A", false)];
        mark_focused(&mut one, &[]);
        assert_eq!(one.map(|w| w.focused), [true, false]);
        let mut two = [workspace("A", true), workspace("B", true)];
        mark_focused(&mut two, &[Window::default()]);
        assert_eq!(two.map(|w| w.focused), [false, false]);
    }

    #[test]
    fn a_focused_window_on_no_known_output_falls_back_to_the_lone_active_workspace() {
        let mut one = [workspace("A", true)];
        mark_focused(&mut one, &[Window { focused: true, ..Window::default() }]);
        assert_eq!(one.map(|w| w.focused), [true]);
    }
}
