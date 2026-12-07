// The bar windows: the active runtime hears the outputs and answers with placements; the windows
// follow them, and each new one asks the runtime to build its content.
use std::rc::{Rc, Weak};

use gtk::glib;
use gtk::prelude::*;

use super::windows::{self, BarWindow, Placement};
use super::{App, outputs};
use crate::engine::{Delivery, Value};

impl App {
    /// Tells the active runtime which outputs are connected; it answers with `set_bars`.
    pub(super) fn send_outputs(&self) {
        self.tell_bars("outputs", Value::Array(outputs::describe_all()));
    }

    /// Sends `kind` to the active runtime's `BarProvider`, once it has placed its bars.
    fn tell_bars(&self, kind: &'static str, payload: Value) {
        let Some(runtime) = self.active.borrow().clone() else { return };
        let callback = runtime.bars.get();
        if callback != 0 {
            runtime.bridge.deliver(Delivery::new(callback, kind, payload));
        }
    }

    /// Brings the windows in line with `placements`, then asks for the content they lack.
    pub(super) fn place(self: &Rc<Self>, placements: &[Placement]) {
        let current: Vec<_> = self
            .windows
            .borrow()
            .iter()
            .map(|(k, w)| (k.clone(), w.output.clone(), w.options.clone()))
            .collect();
        let plan = windows::plan(&current, placements);
        for key in &plan.remove {
            self.drop_window(key);
        }
        for placement in &plan.create {
            self.open_window(placement);
        }
        self.warn_once_if_nothing_matches(placements);
        self.request_content();
    }

    fn open_window(self: &Rc<Self>, placement: &Placement) {
        let Some(monitor) = outputs::monitor(&placement.output) else { return };
        log::debug!("bar {} on {}", placement.window.name, placement.output);
        let window = BarWindow::new(&self.gtk_app, placement, &monitor);
        let (weak, key) = (Rc::downgrade(self), placement.key.clone());
        window.window.connect_close_request(move |_| {
            if let Some(app) = weak.upgrade() {
                app.closed(&key);
            }
            glib::Propagation::Stop
        });
        self.windows.borrow_mut().insert(placement.key.clone(), window);
    }

    // The compositor closed a bar's surface (its output went, or it was disabled): drop it, and on
    // the next idle place bars again, if its output is still there. Not at once: the compositor
    // may be about to remove the output too.
    fn closed(self: &Rc<Self>, key: &str) {
        self.drop_window(key);
        let weak: Weak<Self> = Rc::downgrade(self);
        glib::idle_add_local_once(move || {
            if let Some(app) = weak.upgrade() {
                app.send_outputs();
            }
        });
    }

    // Takes a window down; its content's owner in the runtime is disposed first (`unbuild`), which
    // frees the content's widgets and runs its cleanups.
    fn drop_window(&self, key: &str) {
        let Some(window) = self.windows.borrow_mut().remove(key) else { return };
        if window.has_content {
            self.tell_bars("unbuild", Value::object([("key", key.into())]));
        }
        window.discard();
    }

    pub(super) fn discard_windows(&self) {
        for (_, window) in self.windows.borrow_mut().drain() {
            window.discard();
        }
    }

    fn request_content(&self) {
        let wanted: Vec<(String, String, String)> = self
            .windows
            .borrow()
            .iter()
            .filter(|(_, w)| !w.has_content)
            .map(|(k, w)| (k.clone(), w.options.name.clone(), w.output.clone()))
            .collect();
        for (key, bar, output) in wanted {
            let payload = Value::object([
                ("key", key.into()),
                ("bar", bar.into()),
                ("output", outputs::describe(&output)),
            ]);
            self.tell_bars("build", payload);
        }
    }

    pub(super) fn set_content(&self, key: &str, widget: &gtk::Widget) {
        if let Some(window) = self.windows.borrow_mut().get_mut(key) {
            window.set_content(Some(widget));
            window.has_content = true;
        }
    }

    fn warn_once_if_nothing_matches(&self, placements: &[Placement]) {
        let connected = outputs::describe_all();
        if self.warned_no_match.get() || !placements.is_empty() || connected.is_empty() {
            return;
        }
        self.warned_no_match.set(true);
        let names: Vec<String> = connected.iter().map(outputs::label).collect();
        log::warn!("no bar matches any connected output: {}", names.join(", "));
    }
}
