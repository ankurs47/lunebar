// The compositor (capabilities.md, services.md `svc.compositor`): one backend, chosen at startup,
// fills the lists and reports the capabilities. Both are ready before the first config runs and
// outlive runtimes.
mod backend;
pub mod caps;
pub mod command;
pub mod fake;
mod generic;
mod hyprland;
pub mod items;
mod niri;
mod refetch;
mod service;
mod sway;

pub use service::CompositorService;

use std::cell::{Cell, RefCell};
use std::collections::HashSet;
use std::rc::Rc;
use std::time::Duration;

use gtk::glib;

use crate::platform::wayland::{self, Globals, Registry};
use backend::{Backend, Wayland};
use caps::{Cap, Caps};
use command::Command;
use items::{Items, KeyboardLayouts, Lists, Window, Workspace};

// How long the probe and the backend's first snapshot may take.
const START_TIMEOUT: Duration = Duration::from_secs(5);

/// The backend named by the environment (architecture.md, "Selection"): `LUNEBAR_BACKEND` if set,
/// else the first compositor whose socket variable is set, else generic.
pub fn choose(var: impl Fn(&str) -> Option<String>) -> String {
    if let Some(name) = var("LUNEBAR_BACKEND").filter(|n| !n.is_empty()) {
        return name;
    }
    [("HYPRLAND_INSTANCE_SIGNATURE", "hyprland"), ("NIRI_SOCKET", "niri"), ("SWAYSOCK", "sway")]
        .into_iter()
        .find(|(variable, _)| var(variable).is_some())
        .map_or("generic", |(_, name)| name)
        .to_owned()
}

pub struct Compositor {
    backend: RefCell<Rc<dyn Backend>>,
    items: Rc<Items>,
    caps: Cell<Caps>,
    /// The globals' probe, once made.
    registry: RefCell<Option<Registry>>,
}

impl Compositor {
    /// The backend `name` names; generic for a compositor without one.
    pub fn new(name: &str, var: impl Fn(&str) -> Option<String>) -> Rc<Self> {
        let backend: Rc<dyn Backend> = match name {
            "hyprland" => Rc::new(hyprland::Hyprland::new(
                var("XDG_RUNTIME_DIR"),
                var("HYPRLAND_INSTANCE_SIGNATURE"),
            )),
            "niri" => Rc::new(niri::Niri::new(var("NIRI_SOCKET"))),
            "sway" => Rc::new(sway::Sway::new(var("SWAYSOCK"))),
            "generic" => Rc::new(generic::Generic::default()),
            _ => {
                log::info!(target: "compositor", "no {name} backend yet; using generic");
                Rc::new(generic::Generic::default())
            }
        };
        Rc::new(Self {
            backend: RefCell::new(backend),
            items: Rc::default(),
            caps: Cell::default(),
            registry: RefCell::default(),
        })
    }

    /// Probes the globals once and starts the backend, falling back to generic if a named one
    /// fails; if that fails too, no capability holds. The capabilities are the backend's and what
    /// the globals give, less `restrictions` (`LUNEBAR_CAPS`). Logs the backend and what's
    /// missing, once.
    pub async fn start(&self, display: &gtk::gdk::Display, restrictions: &str) {
        let (caps, problems) = match self.probe(display).await {
            Ok(registry) => {
                let own = self.start_probed(display, &registry).await;
                let available = caps::available(own, &registry.globals, restrictions);
                // It can't be destroyed, so it lives as long as the compositor.
                *self.registry.borrow_mut() = Some(registry);
                available
            }
            Err(e) => {
                log::warn!(target: "compositor", "{e}");
                caps::available(None, &Globals::default(), restrictions)
            }
        };
        problems.iter().for_each(|p| log::warn!(target: "compositor", "{p}"));
        self.caps.set(caps);
        log::info!(target: "compositor", "{}", self.summary());
        // The capabilities gate the lists, so what readers saw before may have changed.
        self.items.changed();
    }

    /// Calls `f` whenever the lists may have changed: after each snapshot, and once started.
    pub fn listen(&self, f: impl Fn() + 'static) {
        self.items.listen(f);
    }

    /// Puts `fake` in place of the backend, with `caps`, `workspaces` and `windows` as if it had
    /// sent them, for `lunebar --test`.
    pub fn fake(
        &self,
        fake: Rc<fake::Fake>,
        caps: Caps,
        workspaces: Vec<Workspace>,
        windows: Vec<Window>,
    ) {
        *self.backend.borrow_mut() = fake;
        self.caps.set(caps);
        self.items.publish(Lists { workspaces, windows, ..Lists::default() });
    }

    // The compositor's globals, probed on GDK's connection.
    async fn probe(&self, display: &gtk::gdk::Display) -> Result<Registry, String> {
        let connection = wayland::connection(display).ok_or("not a Wayland display")?;
        Registry::probe(&connection).await
    }

    // The caps once the backend named, or else generic, has started on `registry`.
    async fn start_probed(&self, display: &gtk::gdk::Display, registry: &Registry) -> Option<Caps> {
        let mut caps = self.start_backend(display, registry).await;
        if caps.is_none() && self.name() != "generic" {
            *self.backend.borrow_mut() = Rc::new(generic::Generic::default());
            caps = self.start_backend(display, registry).await;
        }
        caps
    }

    // The current backend's own caps, or `None` after logging why it didn't start.
    async fn start_backend(
        &self,
        display: &gtk::gdk::Display,
        registry: &Registry,
    ) -> Option<Caps> {
        let backend = self.backend();
        let wayland = Wayland { registry, display };
        within(START_TIMEOUT, backend.start(&wayland, &self.items))
            .await
            .inspect_err(|e| log::warn!(target: "compositor", "{} backend: {e}", backend.name()))
            .ok()
    }

    /// GDK's outputs or their connector names changed: the lists name outputs by connector.
    pub fn outputs_changed(&self) {
        self.backend().outputs_changed();
    }

    /// Runs `command`, or says which capability it needs (`compositor: toggle_overview needs
    /// caps.overview`).
    pub fn run(&self, command: Command) -> Result<(), String> {
        let needs = command.needs();
        if !self.caps().has(needs) {
            return Err(format!("compositor: {} needs caps.{}", command.name(), needs.name()));
        }
        self.backend().run(command).map_err(|e| format!("compositor: {e}"))
    }

    /// Disconnects the backend, for shutdown.
    pub fn stop(&self) {
        self.backend().stop();
    }

    pub fn name(&self) -> &'static str {
        self.backend().name()
    }

    fn backend(&self) -> Rc<dyn Backend> {
        self.backend.borrow().clone()
    }

    pub fn caps(&self) -> Caps {
        self.caps.get()
    }

    /// The workspaces; none without `caps.workspaces`, even if the backend has them (a capability
    /// `LUNEBAR_CAPS` removed).
    pub fn workspaces(&self) -> Vec<Workspace> {
        gated(self.caps().has(Cap::Workspaces), &self.items.workspaces())
    }

    /// The windows; none without `caps.windows`.
    pub fn windows(&self) -> Vec<Window> {
        self.windows_with_fields(self.caps().has(Cap::Windows))
    }

    // The windows, with each field the capabilities allow; none unless `listed`.
    fn windows_with_fields(&self, listed: bool) -> Vec<Window> {
        let caps = self.caps();
        let mut windows = gated(listed, &self.items.windows());
        for w in &mut windows {
            w.urgent &= caps.has(Cap::Urgent);
            w.fullscreen &= caps.has(Cap::Fullscreen);
            w.column = w.column.filter(|_| caps.has(Cap::Columns));
            w.workspace = w.workspace.take().filter(|_| caps.has(Cap::WindowWorkspaces));
        }
        windows
    }

    /// The outputs showing a fullscreen window: one on an active workspace or, where a window's
    /// workspace isn't known, the focused one. None without `caps.fullscreen`.
    pub fn fullscreen_outputs(&self) -> HashSet<String> {
        if !self.caps().has(Cap::Fullscreen) {
            return HashSet::new();
        }
        let workspaces = self.workspaces();
        let shown = |w: &Window| {
            w.workspace
                .as_ref()
                .and_then(|id| workspaces.iter().find(|ws| &ws.id == id))
                .map_or(w.focused, |ws| ws.active)
        };
        // Fullscreen is its own capability: it holds without `caps.windows`.
        self.windows_with_fields(true)
            .into_iter()
            .filter(|w| w.fullscreen && shown(w))
            .filter_map(|w| w.output)
            .collect()
    }

    /// The keyboard layouts; none without `caps.keyboard_layout`.
    pub fn keyboard_layouts(&self) -> KeyboardLayouts {
        let allowed = self.caps().has(Cap::KeyboardLayout);
        if allowed { self.items.keyboard_layouts() } else { KeyboardLayouts::default() }
    }

    /// The binding mode or submap, `None` for the default; `None` without `caps.modes`.
    pub fn mode(&self) -> Option<String> {
        self.items.mode().filter(|_| self.caps().has(Cap::Modes))
    }

    /// Niri's overview is open; `false` without `caps.overview`.
    pub fn overview(&self) -> bool {
        self.caps().has(Cap::Overview) && self.items.overview()
    }

    // "generic backend; missing: move_windows, urgent; 2 workspaces, 3 windows"
    fn summary(&self) -> String {
        let missing: Vec<_> = self.caps().missing().into_iter().map(|c| c.name()).collect();
        format!(
            "{} backend; missing: {}; {} workspaces, {} windows",
            self.name(),
            if missing.is_empty() { "none".to_owned() } else { missing.join(", ") },
            self.workspaces().len(),
            self.windows().len(),
        )
    }
}

fn gated<T: Clone>(allowed: bool, items: &[T]) -> Vec<T> {
    if allowed { items.to_vec() } else { Vec::new() }
}

/// `future`'s result, or an error after `timeout`.
async fn within<T>(
    timeout: Duration,
    future: impl Future<Output = Result<T, String>>,
) -> Result<T, String> {
    glib::future_with_timeout(timeout, future)
        .await
        .unwrap_or_else(|_| Err(format!("no answer within {} s", timeout.as_secs())))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::env;

    #[test]
    fn lunebar_backend_wins() {
        assert_eq!(choose(env(&[("LUNEBAR_BACKEND", "generic"), ("SWAYSOCK", "/s")])), "generic");
    }

    #[test]
    fn socket_variables_in_order() {
        let all = [("SWAYSOCK", "/s"), ("NIRI_SOCKET", "/n"), ("HYPRLAND_INSTANCE_SIGNATURE", "x")];
        assert_eq!(choose(env(&all)), "hyprland");
        assert_eq!(choose(env(&all[..2])), "niri");
        assert_eq!(choose(env(&all[..1])), "sway");
        assert_eq!(choose(env(&[("LUNEBAR_BACKEND", "")])), "generic");
    }

    #[test]
    fn lists_are_empty_without_their_capability() {
        let compositor = Compositor::new("generic", |_| None);
        compositor.items.publish(Lists {
            workspaces: vec![Workspace::default()],
            windows: vec![Window::default()],
            ..Lists::default()
        });
        compositor.caps.set(Caps::of(&[Cap::Windows]));
        assert!(compositor.workspaces().is_empty());
        assert_eq!(compositor.windows().len(), 1);
        compositor.caps.set(Caps::of(&[Cap::Workspaces]));
        assert_eq!(compositor.workspaces().len(), 1);
        assert!(compositor.windows().is_empty());
    }

    #[test]
    fn window_fields_are_neutral_without_their_capability() {
        let compositor = Compositor::new("niri", |_| None);
        let window = Window {
            urgent: true,
            fullscreen: true,
            column: Some(2),
            workspace: Some("1".into()),
            ..Window::default()
        };
        compositor.items.publish(Lists { windows: vec![window.clone()], ..Lists::default() });
        compositor.caps.set(Caps::of(&[Cap::Windows]));
        assert_eq!(compositor.windows(), [Window::default()]);
        compositor.caps.set(Caps::of(&[
            Cap::Windows,
            Cap::Urgent,
            Cap::Fullscreen,
            Cap::Columns,
            Cap::WindowWorkspaces,
        ]));
        assert_eq!(compositor.windows(), [window]);
    }

    #[test]
    fn an_output_is_fullscreen_while_it_shows_a_fullscreen_window() {
        let compositor = Compositor::new("sway", |_| None);
        let ws = |id: &str, output: &str, active| Workspace {
            id: id.into(),
            output: Some(output.into()),
            active,
            ..Workspace::default()
        };
        let full = |workspace: Option<&str>, output: &str, focused| Window {
            workspace: workspace.map(str::to_owned),
            output: Some(output.into()),
            focused,
            fullscreen: true,
            ..Window::default()
        };
        let windows = vec![
            full(Some("1"), "A", false),
            // On a workspace that isn't shown.
            full(Some("2"), "B", false),
            // Its workspace unknown: only while focused.
            full(None, "C", true),
            full(None, "D", false),
            Window { output: Some("E".into()), ..Window::default() },
        ];
        let workspaces = vec![ws("1", "A", true), ws("2", "B", false)];
        compositor.items.publish(Lists { workspaces, windows, ..Lists::default() });
        let all = [Cap::Workspaces, Cap::Windows, Cap::WindowWorkspaces, Cap::Fullscreen];
        compositor.caps.set(Caps::of(&all));
        let mut outputs: Vec<_> = compositor.fullscreen_outputs().into_iter().collect();
        outputs.sort();
        assert_eq!(outputs, ["A", "C"]);
        compositor.caps.set(Caps::of(&all[..3]));
        assert!(compositor.fullscreen_outputs().is_empty());
    }

    #[test]
    fn fullscreen_outputs_need_no_window_list() {
        let compositor = Compositor::new("generic", |_| None);
        let window = Window {
            output: Some("A".into()),
            focused: true,
            fullscreen: true,
            ..Window::default()
        };
        compositor.items.publish(Lists { windows: vec![window], ..Lists::default() });
        compositor.caps.set(Caps::of(&[Cap::Fullscreen]));
        assert!(compositor.windows().is_empty());
        assert_eq!(compositor.fullscreen_outputs(), HashSet::from(["A".to_owned()]));
    }

    #[test]
    fn keyboard_layouts_overview_and_mode_need_their_capabilities() {
        let compositor = Compositor::new("niri", |_| None);
        let layouts = KeyboardLayouts { names: vec!["US".into()], current: Some(0) };
        compositor.items.publish(Lists {
            keyboard_layouts: layouts.clone(),
            mode: Some("resize".into()),
            overview: true,
            ..Lists::default()
        });
        assert!(!compositor.overview());
        assert_eq!(compositor.keyboard_layouts(), KeyboardLayouts::default());
        assert_eq!(compositor.mode(), None);
        compositor.caps.set(Caps::of(&[Cap::Overview, Cap::KeyboardLayout, Cap::Modes]));
        assert!(compositor.overview());
        assert_eq!(compositor.keyboard_layouts(), layouts);
        assert_eq!(compositor.mode().as_deref(), Some("resize"));
    }

    #[test]
    fn hyprland_finds_its_instance_under_the_runtime_dir() {
        assert_eq!(Compositor::new("hyprland", |_| None).name(), "hyprland");
    }

    #[test]
    fn commands_need_their_capability() {
        let compositor = Compositor::new("niri", |_| None);
        assert_eq!(compositor.name(), "niri");
        assert_eq!(
            compositor.run(Command::ToggleOverview),
            Err("compositor: toggle_overview needs caps.overview".to_owned())
        );
        compositor.caps.set(Caps::of(&[Cap::Overview]));
        // Not connected: the call says so.
        assert_eq!(
            compositor.run(Command::ToggleOverview),
            Err("compositor: NIRI_SOCKET isn't set".to_owned())
        );
    }

    #[test]
    fn unwritten_backends_are_generic() {
        assert_eq!(Compositor::new("sway", |_| None).name(), "sway");
        assert_eq!(Compositor::new("river", |_| None).name(), "generic");
    }
}
