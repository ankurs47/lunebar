// The generic backend (capabilities.md): Wayland protocols only, for any compositor without an
// IPC backend. Workspaces from ext-workspace-v1, windows from wlr-foreign-toplevel-management,
// both on GDK's connection.
mod commands;
mod toplevels;
mod workspaces;

use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::{Rc, Weak};

use futures_util::future::LocalBoxFuture;
use gtk::prelude::*;
use wayland_client::protocol::wl_registry::WlRegistry;
use wayland_client::protocol::wl_seat::WlSeat;
use wayland_client::{Proxy, QueueHandle};
use wayland_protocols::ext::workspace::v1::client::ext_workspace_handle_v1::ExtWorkspaceHandleV1;
use wayland_protocols::ext::workspace::v1::client::ext_workspace_manager_v1::ExtWorkspaceManagerV1;
use wayland_protocols_wlr::foreign_toplevel::v1::client::zwlr_foreign_toplevel_handle_v1::ZwlrForeignToplevelHandleV1;
use wayland_protocols_wlr::foreign_toplevel::v1::client::zwlr_foreign_toplevel_manager_v1::ZwlrForeignToplevelManagerV1;

use super::backend::{Backend, Wayland};
use super::caps::{Cap, Caps};
use super::command::Command;
use super::items::{Items, Lists, Window, Workspace};
use crate::platform::wayland::{Globals, Pump, Registry, Synced};
use toplevels::Toplevels;
use workspaces::Workspaces;

const WORKSPACES: &str = "ext_workspace_manager_v1";
const TOPLEVELS: &str = "zwlr_foreign_toplevel_manager_v1";
const SEAT: &str = "wl_seat";

/// What the generic backend gives, from the globals `globals` lists. `windows` covers focusing a
/// window, which activates it on a seat, so it needs one too. No capability that is only a command
/// the protocols lack (`power_off_monitors`) is among them.
fn caps_from(globals: &Globals) -> Caps {
    let pairs = [
        (Cap::Workspaces, globals.has(WORKSPACES)),
        (Cap::Windows, globals.has(TOPLEVELS) && globals.has(SEAT)),
        (Cap::Fullscreen, globals.has(TOPLEVELS)),
    ];
    pairs.into_iter().filter(|(_, has)| *has).fold(Caps::default(), |caps, (c, _)| caps.with(c))
}

/// The state the generic queue's events are dispatched to.
pub struct State {
    workspaces: Workspaces,
    toplevels: Toplevels,
    /// A `done` committed changes since the lists were last taken.
    changed: bool,
    /// Names the outputs by connector.
    display: gtk::gdk::Display,
    /// What the commands act on, by the handles' protocol ids.
    workspace_handles: HashMap<u32, ExtWorkspaceHandleV1>,
    toplevel_handles: HashMap<u32, ToplevelHandle>,
    workspace_manager: Option<ExtWorkspaceManagerV1>,
    seat: Option<WlSeat>,
}

type ToplevelHandle = ZwlrForeignToplevelHandleV1;

impl State {
    fn new(display: gtk::gdk::Display) -> Self {
        Self {
            workspaces: Workspaces::default(),
            toplevels: Toplevels::default(),
            changed: false,
            display,
            workspace_handles: HashMap::new(),
            toplevel_handles: HashMap::new(),
            workspace_manager: None,
            seat: None,
        }
    }

    // Binds what the compositor offers; each manager sends its current state, then changes.
    fn bind(&mut self, registry: &WlRegistry, globals: &Globals, handle: &QueueHandle<State>) {
        if let Some(g) = globals.find(WORKSPACES) {
            self.workspace_manager = Some(registry.bind(g.name, 1, handle, ()));
        }
        if let Some(g) = globals.find(TOPLEVELS) {
            registry.bind::<ZwlrForeignToplevelManagerV1, _, _>(
                g.name,
                g.version.min(3),
                handle,
                (),
            );
        }
        if let Some(g) = globals.find(SEAT) {
            self.seat = Some(registry.bind(g.name, 1, handle, ()));
        }
    }

    fn take_changes(&mut self) -> Option<(Vec<Workspace>, Vec<Window>)> {
        if !std::mem::take(&mut self.changed) {
            return None;
        }
        let connectors = connectors(&self.display);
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
fn connectors(display: &gtk::gdk::Display) -> HashMap<u32, String> {
    display
        .monitors()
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
        wayland: &'a Wayland<'a>,
        items: &Rc<Items>,
    ) -> LocalBoxFuture<'a, Result<Caps, String>> {
        let items = Rc::downgrade(items);
        *self.items.borrow_mut() = items.clone();
        Box::pin(async move {
            let state = State::new(wayland.display.clone());
            let pump = Pump::new(wayland.registry.connection(), state, State::take_changes, {
                move |(workspaces, windows)| publish(&items, workspaces, windows)
            });
            let Registry { globals, proxy, .. } = wayland.registry;
            let synced = pump.with(|state, handle| {
                state.bind(proxy, globals, handle);
                Synced::request(wayland.registry.connection(), handle)
            });
            synced.await.map_err(|_| "the first snapshot was dropped".to_owned())?;
            *self.pump.borrow_mut() = Some(pump);
            Ok(caps_from(globals))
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

    // The protocols focus and close; the rest needs a compositor's own IPC.
    fn run(&self, command: Command) -> Result<(), String> {
        if !commands::supported(&command) {
            return Err(format!("{} isn't supported without a compositor backend", command.name()));
        }
        let pump = self.pump.borrow();
        let pump = pump.as_ref().ok_or("the generic backend isn't running")?;
        pump.with(|state, _| state.run(&command))
    }

    fn stop(&self) {
        self.pump.borrow_mut().take();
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
    items.publish(Lists { workspaces, windows, ..Lists::default() });
}

crate::delegate_probe!(State);

#[cfg(test)]
mod tests {
    use super::*;
    use crate::platform::wayland::Global;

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
        let all =
            caps_from(&globals(&[WORKSPACES, TOPLEVELS, SEAT, "zwlr_output_power_manager_v1"]));
        // The output-power global gives nothing: generic can't send the command.
        assert_eq!(all, Caps::of(&[Cap::Workspaces, Cap::Windows, Cap::Fullscreen]));
        // Windows can't be focused without a seat, so they aren't offered.
        let seatless = caps_from(&globals(&[WORKSPACES, TOPLEVELS]));
        assert_eq!(seatless, Caps::of(&[Cap::Workspaces, Cap::Fullscreen]));
    }

    #[test]
    fn commands_are_errors_not_silent() {
        let generic = Generic::default();
        let error = generic.run(Command::PowerOffMonitors);
        assert_eq!(
            error,
            Err("power_off_monitors isn't supported without a compositor backend".to_owned())
        );
        let stopped = generic.run(Command::FocusWindow("1".into()));
        assert_eq!(stopped, Err("the generic backend isn't running".to_owned()));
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
