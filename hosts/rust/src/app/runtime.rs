// The JS runtimes: the active one fills the bars; a reload starts a pending one, which replaces it
// once it loads, or is shut down if it fails.
use std::cell::{Cell, RefCell};
use std::rc::Rc;

use gtk::prelude::*;

use super::{App, host};
use crate::bridge::{Bridge, Options};
use crate::engine::JsError;
use crate::host::secrets::keyring::SecretService;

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
    /// The compositor is up: starts the first runtime, which fills the bars once it has loaded.
    pub(super) fn start_first_runtime(self: &Rc<Self>) {
        let runtime = match self.new_runtime() {
            Ok(runtime) => runtime,
            Err(e) => {
                // Nothing can fill the bars without a runtime.
                log::error!("{e}");
                self.reloaded(&Err(e));
                return self.gtk_app.quit();
            }
        };
        if let Err(unused) = self.runtimes.borrow_mut().start(runtime.clone()) {
            return unused.bridge.shutdown();
        }
        self.boot(&runtime, Role::Active);
    }

    // A runtime with nothing loaded yet.
    fn new_runtime(self: &Rc<Self>) -> Result<Rc<Runtime>, String> {
        let bridge = self.start_bridge().map_err(|e| format!("can't start the JS runtime: {e}"))?;
        Ok(Rc::new(Runtime {
            bridge,
            bars: Cell::new(0),
            styles: RefCell::new(None),
            hidden: RefCell::default(),
        }))
    }

    // Runs boot.js, which loads the config and calls back through the app's host functions
    // (host.rs). The runtime is in `runtimes` already: those calls find it by its bridge.
    fn boot(&self, runtime: &Runtime, role: Role) {
        if let Err(e) = runtime.bridge.import("lunebar:/lunebar/runtime/boot.js") {
            log::error!("boot.js failed: {e}");
            match role {
                Role::Pending => self.reject(format!("boot.js failed: {e}")),
                Role::Active => {
                    let error = format!("boot.js failed: {e}");
                    self.config_failed(&error);
                    self.reloaded(&Err(error));
                }
            }
        }
    }

    fn start_bridge(self: &Rc<Self>) -> Result<Rc<Bridge>, JsError> {
        let quit = self.gtk_app.clone();
        let weak = Rc::downgrade(self);
        let options = Options {
            config_dir: self.config_dir.clone(),
            test_file: None,
            on_exit: Box::new(move |_| quit.quit()),
            register: Some(Box::new(move |host, bridge| host::register(host, bridge, &weak))),
            services: self.services.clone(),
            apps: self.apps.clone(),
            http: self.http.clone(),
            keyring: Some(Rc::new(SecretService)),
        };
        Bridge::start(options)
    }

    /// Loads the config again in a new runtime; the running one stays until it loads. Before the
    /// first runtime starts there is nothing to reload: it loads the config as it is by then.
    pub(super) fn reload(self: &Rc<Self>) {
        if self.active().is_none() {
            return log::debug!("reload: the first runtime hasn't started");
        }
        let runtime = match self.new_runtime() {
            Ok(runtime) => runtime,
            Err(e) => {
                log::error!("{e}");
                self.config_failed(&e);
                return self.reloaded(&Err(e));
            }
        };
        let replaced = self.runtimes.borrow_mut().reload(runtime.clone());
        match replaced {
            Ok(stale) => stale.into_iter().for_each(|stale| stale.bridge.shutdown()),
            Err(unused) => return unused.bridge.shutdown(),
        }
        self.boot(&runtime, Role::Pending);
    }

    pub(super) fn active(&self) -> Option<Rc<Runtime>> {
        self.runtimes.borrow().active().cloned()
    }

    pub(super) fn is_reloading(&self) -> bool {
        self.runtimes.borrow().is_reloading()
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
        let runtimes = self.runtimes.borrow();
        let is = |r: Option<&Rc<Runtime>>| r.filter(|r| Rc::ptr_eq(&r.bridge, bridge)).cloned();
        is(runtimes.active())
            .map(|r| (Role::Active, r))
            .or_else(|| is(runtimes.pending()).map(|r| (Role::Pending, r)))
    }

    /// The pending runtime loaded: it fills the bars, and the old one is shut down.
    pub(super) fn accept(&self, notify_errors: bool) {
        let accepted = self.runtimes.borrow_mut().accept();
        let Some((new, old)) = accepted else { return };
        // Frees its widgets, which leave the windows; the new runtime fills them below.
        old.bridge.shutdown();
        for window in self.windows.borrow_mut().values_mut() {
            window.has_content = false;
        }
        // Before its styles, whose errors it may not want shown.
        self.config_ran(notify_errors, None);
        self.apply_styles(&new);
        self.watch_config(&new);
        self.send_outputs();
        self.reloaded(&Ok(()));
    }

    pub(super) fn reject(&self, error: String) {
        let failed = self.runtimes.borrow_mut().reject();
        // From the failed runtime's own JS: shutdown is safe there, its engine goes once the entry
        // returns.
        if let Some(failed) = failed {
            failed.bridge.shutdown();
        }
        self.config_failed(&error);
        self.reloaded(&Err(error));
    }

    /// A config runs, with its `notify_errors`; `error` is the user's config's when the default
    /// runs in its place (at startup).
    pub(super) fn config_ran(&self, notify_errors: bool, error: Option<&str>) {
        self.edit_errors.config_ran(notify_errors, error);
    }

    pub(super) fn config_failed(&self, error: &str) {
        self.edit_errors.config_failed(error);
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
        let runtimes = self.runtimes.borrow_mut().take_all();
        runtimes.into_iter().for_each(|runtime| runtime.bridge.shutdown());
    }
}
