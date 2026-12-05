// The compositor (capabilities.md, services.md `svc.compositor`): one backend, chosen at startup,
// fills the lists and reports the capabilities. Both are ready before the first config runs and
// outlive runtimes.
mod backend;
pub mod caps;
mod generic;
pub mod items;

use std::cell::Cell;
use std::pin::pin;
use std::rc::Rc;
use std::time::Duration;

use futures_util::future::{Either, select};
use gtk::glib;

use crate::wayland;
use backend::Backend;
use caps::{Cap, Caps};
use items::{Items, Window, Workspace};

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
    backend: Box<dyn Backend>,
    items: Rc<Items>,
    caps: Cell<Caps>,
}

impl Compositor {
    /// The backend `name` names; generic until the others are written.
    pub fn new(name: &str) -> Rc<Self> {
        if name != "generic" {
            log::info!(target: "compositor", "no {name} backend yet; using generic");
        }
        Rc::new(Self {
            backend: Box::new(generic::Generic::default()),
            items: Rc::default(),
            caps: Cell::default(),
        })
    }

    /// Probes the globals and starts the backend; without either, no capability holds. Logs the
    /// backend and what's missing, once.
    pub async fn start(&self, display: &gtk::gdk::Display) {
        let caps = match within(START_TIMEOUT, self.try_start(display)).await {
            Ok(caps) => caps,
            Err(e) => {
                log::warn!(target: "compositor", "{} backend: {e}", self.backend.name());
                Caps::default()
            }
        };
        let (caps, problems) =
            caps.restricted_by(&std::env::var("LUNEBAR_CAPS").unwrap_or_default());
        problems.iter().for_each(|p| log::warn!(target: "compositor", "{p}"));
        self.caps.set(caps);
        log::info!(target: "compositor", "{}", self.summary());
    }

    async fn try_start(&self, display: &gtk::gdk::Display) -> Result<Caps, String> {
        let connection = wayland::connection(display).ok_or("not a Wayland display")?;
        self.backend.start(&connection, &self.items).await
    }

    /// GDK's outputs or their connector names changed: the lists name outputs by connector.
    pub fn outputs_changed(&self) {
        self.backend.outputs_changed();
    }

    /// Disconnects the backend, for shutdown.
    pub fn stop(&self) {
        self.backend.stop();
    }

    pub fn name(&self) -> &'static str {
        self.backend.name()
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
        gated(self.caps().has(Cap::Windows), &self.items.windows())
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
    match select(pin!(future), pin!(glib::timeout_future(timeout))).await {
        Either::Left((result, _)) => result,
        Either::Right(_) => Err(format!("didn't start within {} s", timeout.as_secs())),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn env<'a>(vars: &'a [(&str, &str)]) -> impl Fn(&str) -> Option<String> + 'a {
        |name| vars.iter().find(|(k, _)| *k == name).map(|(_, v)| (*v).to_owned())
    }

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
        let compositor = Compositor::new("generic");
        compositor.items.set_workspaces(vec![Workspace::default()]);
        compositor.items.set_windows(vec![Window::default()]);
        compositor.caps.set(Caps::of(&[Cap::Windows]));
        assert!(compositor.workspaces().is_empty());
        assert_eq!(compositor.windows().len(), 1);
        compositor.caps.set(Caps::of(&[Cap::Workspaces]));
        assert_eq!(compositor.workspaces().len(), 1);
        assert!(compositor.windows().is_empty());
    }
}
