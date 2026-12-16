// The JS runtimes: the active one fills the bars; a reload starts a pending one, which replaces it
// once it loads, or is shut down if it fails.
use std::cell::{Cell, RefCell};
use std::rc::Rc;

use gtk::glib;
use gtk::prelude::*;

use super::edit_errors::Part;
use super::{App, host};
use crate::bridge::{Bridge, Options};
use crate::host::keyring::SecretService;

/// One runtime and what it told the app.
pub(super) struct Runtime {
    pub(super) bridge: Rc<Bridge>,
    /// The callback its `BarProvider` answers on; 0 until it placed its bars.
    pub(super) bars: Cell<u32>,
    /// The theme and base style it asked for, applied once it runs.
    pub(super) styles: RefCell<Option<(String, bool)>>,
    /// The hidden bars' keys it was last told, sorted.
    pub(super) hidden: RefCell<Vec<String>>,
}

/// Whether a runtime is the one filling the bars, or a reload being tried.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum Role {
    Active,
    Pending,
}

impl App {
    // Starts a runtime in `role` and runs boot.js, which loads the config and calls back through
    // the app's host functions (host.rs).
    pub(super) fn start_runtime(self: &Rc<Self>, role: Role) {
        let Some(bridge) = self.start_bridge() else { return };
        let runtime = Rc::new(Runtime {
            bridge: bridge.clone(),
            bars: Cell::new(0),
            styles: RefCell::new(None),
            hidden: RefCell::default(),
        });
        match role {
            Role::Active => *self.active.borrow_mut() = Some(runtime),
            Role::Pending => *self.pending.borrow_mut() = Some(runtime),
        }
        if let Err(e) = bridge.import("lunebar:/lunebar/boot.js") {
            log::error!("boot.js failed: {e}");
            if role == Role::Pending {
                self.reject(format!("boot.js failed: {e}"));
            }
        }
    }

    fn start_bridge(self: &Rc<Self>) -> Option<Rc<Bridge>> {
        let quit = self.gtk_app.clone();
        let weak = Rc::downgrade(self);
        let options = Options {
            config_dir: self.config_dir.clone(),
            test_file: None,
            on_exit: Box::new(move |_| quit.quit()),
            register: Some(Box::new(move |host, bridge| host::register(host, bridge, &weak))),
            services: self.services.clone(),
            http: self.http.clone(),
            keyring: Some(Rc::new(SecretService)),
        };
        match Bridge::start(options) {
            Ok(bridge) => Some(bridge),
            Err(e) => {
                log::error!("can't start the JS runtime: {e}");
                self.reloaded(&Err(format!("can't start the JS runtime: {e}")));
                None
            }
        }
    }

    /// Loads the config again in a new runtime; the running one stays until it loads.
    pub(super) fn reload(self: &Rc<Self>) {
        if let Some(stale) = self.pending.borrow_mut().take() {
            stale.bridge.shutdown();
        }
        self.start_runtime(Role::Pending);
    }

    /// A reload asked for from outside (`msg reload`, SIGHUP). An edit the watch hasn't reported yet
    /// is in this load, so reporting it would load the config twice. The watch's own reloads don't
    /// cancel: a second file's edit right after the first must still reload.
    pub(super) fn reload_requested(self: &Rc<Self>) {
        if let Some(watch) = &*self.config_watch.borrow() {
            watch.cancel_pending();
        }
        self.reload();
    }

    pub(super) fn role_of(&self, bridge: &Rc<Bridge>) -> Option<(Role, Rc<Runtime>)> {
        let is = |slot: &RefCell<Option<Rc<Runtime>>>| {
            slot.borrow().as_ref().filter(|r| Rc::ptr_eq(&r.bridge, bridge)).cloned()
        };
        is(&self.active)
            .map(|r| (Role::Active, r))
            .or_else(|| is(&self.pending).map(|r| (Role::Pending, r)))
    }

    /// The pending runtime loaded: it fills the bars, and the old one is shut down.
    pub(super) fn accept(&self, notify_errors: bool) {
        let Some(new) = self.pending.borrow_mut().take() else { return };
        let old = self.active.borrow_mut().replace(new.clone());
        if let Some(old) = old {
            // Frees its widgets, which leave the windows; the new runtime fills them below.
            old.bridge.shutdown();
        }
        for window in self.windows.borrow_mut().values_mut() {
            window.has_content = false;
        }
        self.apply_styles(&new);
        self.watch_config(&new);
        self.send_outputs();
        self.config_ran(notify_errors, None);
        self.reloaded(&Ok(()));
    }

    // Called from the failed runtime's own JS, so it's shut down once that returns.
    pub(super) fn reject(&self, error: String) {
        if let Some(failed) = self.pending.borrow_mut().take() {
            glib::idle_add_local_once(move || failed.bridge.shutdown());
        }
        self.config_failed(&error);
        self.reloaded(&Err(error));
    }

    /// A config runs, with its `notify_errors`; `error` is the user's config's when the default
    /// runs in its place (at startup).
    pub(super) fn config_ran(&self, notify_errors: bool, error: Option<&str>) {
        self.edit_errors.set_enabled(notify_errors);
        match error {
            Some(error) => self.edit_errors.fail(Part::Config, error),
            None => self.edit_errors.clear(Part::Config),
        }
    }

    pub(super) fn config_failed(&self, error: &str) {
        self.edit_errors.fail(Part::Config, error);
    }

    pub(super) fn apply_styles(&self, runtime: &Runtime) {
        if let (Some(styles), Some((theme, base))) =
            (&*self.styles.borrow(), &*runtime.styles.borrow())
        {
            styles.configure(theme, *base);
        }
    }

    pub(super) fn watch_config(&self, runtime: &Runtime) {
        if let Some(watch) = &*self.config_watch.borrow() {
            watch.watch(runtime.bridge.module_files());
        }
    }

    pub(super) fn shutdown_runtimes(&self) {
        let runtimes = [self.pending.borrow_mut().take(), self.active.borrow_mut().take()];
        for runtime in runtimes.into_iter().flatten() {
            runtime.bridge.shutdown();
        }
    }
}
