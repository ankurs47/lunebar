// The running bar (architecture.md, "Reload and errors"): GTK's application, the styles, the bar
// windows, and the JS runtimes that fill them. A config change loads the config in a new runtime;
// if it loads, the bars swap to it and the old runtime is shut down, else the old one keeps
// running. Windows and services outlive runtimes.
mod commands;
mod host;
mod outputs;
pub mod styles;
pub mod windows;

use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::path::PathBuf;
use std::process::ExitCode;
use std::rc::{Rc, Weak};
use std::time::Instant;

use futures_channel::oneshot;
use gtk::prelude::*;
use gtk::{gio, glib};

use crate::bridge::{Bridge, Options};
use crate::compositor::{self, Compositor};
use crate::engine::{Delivery, Value};
use crate::host::files::FileWatch;
use crate::ipc::Paths;
use crate::ipc::instance;
use crate::ipc::lock::InstanceLock;
use crate::ipc::server::{Answer, Replied, Server};
use crate::services::Services;
use styles::Styles;
use windows::{BarWindow, Placement};

const SIGHUP: i32 = 1;
const SIGINT: i32 = 2;
const SIGTERM: i32 = 15;

/// How the bar was started.
pub struct Settings {
    pub config_dir: PathBuf,
    pub paths: Paths,
    /// `--replace`: quit the bar running on this display first.
    pub replace: bool,
    /// The `--log-level` spec in force, for `lunebar msg info`.
    pub log_level: String,
}

/// Runs the bar until it quits; exits with 1 at once when another bar holds the display.
pub fn run(settings: Settings) -> ExitCode {
    let lock = match instance::claim(&settings.paths, settings.replace, instance::REPLACE_WAIT) {
        Ok(lock) => lock,
        Err(e) => {
            log::error!("{e}");
            return ExitCode::from(1);
        }
    };
    let gtk_app =
        gtk::Application::new(Some("dev.lunebar.Lunebar"), gio::ApplicationFlags::NON_UNIQUE);
    let app = App::new(gtk_app.clone(), settings, lock);
    let weak = Rc::downgrade(&app);
    gtk_app.connect_startup(move |_| {
        if let Some(app) = weak.upgrade() {
            app.startup();
        }
    });
    // Bars come from the config, not from activation; the handler keeps GIO from warning.
    gtk_app.connect_activate(|_| {});
    let weak = Rc::downgrade(&app);
    gtk_app.connect_shutdown(move |_| {
        if let Some(app) = weak.upgrade() {
            app.shutdown();
        }
    });
    let status = gtk_app.run_with_args::<&str>(&[]);
    ExitCode::from(status.get())
}

/// One runtime and what it told the app.
struct Runtime {
    bridge: Rc<Bridge>,
    /// The callback its `BarProvider` answers on; 0 until it placed its bars.
    bars: Cell<u32>,
    /// The theme and base style it asked for, applied once it runs.
    styles: RefCell<Option<(String, bool)>>,
}

/// Whether a runtime is the one filling the bars, or a reload being tried.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Role {
    Active,
    Pending,
}

pub struct App {
    gtk_app: gtk::Application,
    config_dir: PathBuf,
    windows: RefCell<HashMap<String, BarWindow>>,
    active: RefCell<Option<Rc<Runtime>>>,
    pending: RefCell<Option<Rc<Runtime>>>,
    styles: RefCell<Option<Styles>>,
    compositor: Rc<Compositor>,
    services: Rc<Services>,
    // Starts the compositor, then the first runtime; cancelled by shutdown.
    compositor_start: RefCell<Option<glib::JoinHandle<()>>>,
    config_watch: RefCell<Option<FileWatch>>,
    // Keeps the application running while no window is open (every output unplugged).
    hold: RefCell<Option<gio::ApplicationHoldGuard>>,
    sources: RefCell<Vec<glib::SourceId>>,
    monitors_handler: RefCell<Option<(gio::ListModel, glib::SignalHandlerId)>>,
    warned_no_match: Cell<bool>,
    // The socket `lunebar msg` reaches, and the lock that makes this the display's one bar.
    socket: PathBuf,
    server: RefCell<Option<Server>>,
    _lock: InstanceLock,
    reload_waiters: RefCell<Vec<oneshot::Sender<Result<(), String>>>>,
    // `msg quit` arrived: quit once its reply is written.
    quitting: Cell<bool>,
    started: Instant,
    log_level: String,
}

impl App {
    fn new(gtk_app: gtk::Application, settings: Settings, lock: InstanceLock) -> Rc<Self> {
        let var = |v: &str| std::env::var(v).ok();
        let compositor = Compositor::new(&compositor::choose(var), var);
        Rc::new(Self {
            gtk_app,
            config_dir: settings.config_dir,
            windows: RefCell::default(),
            active: RefCell::default(),
            pending: RefCell::default(),
            styles: RefCell::default(),
            services: Services::new(compositor.clone()),
            compositor,
            compositor_start: RefCell::default(),
            config_watch: RefCell::default(),
            hold: RefCell::default(),
            sources: RefCell::default(),
            monitors_handler: RefCell::default(),
            warned_no_match: Cell::new(false),
            socket: settings.paths.socket,
            server: RefCell::default(),
            _lock: lock,
            reload_waiters: RefCell::default(),
            quitting: Cell::new(false),
            started: Instant::now(),
            log_level: settings.log_level,
        })
    }

    // Answers `lunebar msg` on the main loop; without the socket the bar runs on, unreachable.
    fn listen(self: &Rc<Self>) {
        let weak = Rc::downgrade(self);
        let answer: Answer = Rc::new(move |request| match weak.upgrade() {
            Some(app) => app.answer(request),
            None => Box::pin(std::future::ready(Err("the bar is quitting".to_owned()))),
        });
        let weak = Rc::downgrade(self);
        let replied: Replied = Rc::new(move || {
            if let Some(app) = weak.upgrade().filter(|app| app.quitting.get()) {
                app.gtk_app.quit();
            }
        });
        match Server::bind(&self.socket, answer, replied) {
            Ok(server) => *self.server.borrow_mut() = Some(server),
            Err(e) => log::error!("can't listen on {}: {e}", self.socket.display()),
        }
    }

    fn startup(self: &Rc<Self>) {
        if !gtk4_layer_shell::is_supported() {
            log::error!("the compositor doesn't support wlr-layer-shell");
            return self.gtk_app.quit();
        }
        *self.hold.borrow_mut() = Some(self.gtk_app.hold());
        pin_gtk_theme();
        self.handle_signals();
        self.listen();
        let display = gtk::gdk::Display::default().expect("GTK has started");
        *self.styles.borrow_mut() = Some(Styles::new(&display, &self.config_dir));
        crate::icons::register(&display);
        self.follow_monitors(&display);
        let weak = Rc::downgrade(self);
        *self.config_watch.borrow_mut() = Some(FileWatch::new(move |paths| {
            if let Some(app) = weak.upgrade() {
                log::info!(
                    "{} changed, reloading the config",
                    paths.first().map_or_else(String::new, |p| p.display().to_string())
                );
                app.reload();
            }
        }));
        self.start_compositor(display);
    }

    // The config runs once the capabilities are known (capabilities.md, "Static").
    fn start_compositor(self: &Rc<Self>, display: gtk::gdk::Display) {
        let (weak, compositor) = (Rc::downgrade(self), self.compositor.clone());
        let start = glib::spawn_future_local(async move {
            compositor.start(&display).await;
            if let Some(app) = weak.upgrade() {
                app.start_runtime(Role::Active);
            }
        });
        *self.compositor_start.borrow_mut() = Some(start);
    }

    fn outputs_changed(&self) {
        self.compositor.outputs_changed();
        self.send_outputs();
    }

    // A clean exit on systemd's stop or Ctrl-C, so everything is freed; SIGHUP reloads.
    fn handle_signals(self: &Rc<Self>) {
        let mut sources = self.sources.borrow_mut();
        for signal in [SIGTERM, SIGINT] {
            let app = self.gtk_app.clone();
            sources.push(glib_unix::unix_signal_add_local(signal, move || {
                app.quit();
                glib::ControlFlow::Continue
            }));
        }
        let weak = Rc::downgrade(self);
        sources.push(glib_unix::unix_signal_add_local(SIGHUP, move || {
            if let Some(app) = weak.upgrade() {
                app.reload_requested();
            }
            glib::ControlFlow::Continue
        }));
    }

    // Outputs change on hotplug, and a new monitor's connector name arrives after the monitor does.
    fn follow_monitors(self: &Rc<Self>, display: &gtk::gdk::Display) {
        let monitors = display.monitors();
        let weak = Rc::downgrade(self);
        let id = monitors.connect_items_changed(move |list, position, _, added| {
            let Some(app) = weak.upgrade() else { return };
            (position..position + added)
                .filter_map(|i| list.item(i).and_downcast())
                .for_each(|m| app.follow_connector(&m));
            app.outputs_changed();
        });
        (0..monitors.n_items())
            .filter_map(|i| monitors.item(i).and_downcast())
            .for_each(|m| self.follow_connector(&m));
        *self.monitors_handler.borrow_mut() = Some((monitors, id));
    }

    fn follow_connector(self: &Rc<Self>, monitor: &gtk::gdk::Monitor) {
        let weak = Rc::downgrade(self);
        monitor.connect_connector_notify(move |_| {
            if let Some(app) = weak.upgrade() {
                app.outputs_changed();
            }
        });
    }

    fn shutdown(&self) {
        self.server.borrow_mut().take();
        // A `msg reload` still waiting hears the bar quit.
        self.reload_waiters.borrow_mut().clear();
        for id in self.sources.borrow_mut().drain(..) {
            id.remove();
        }
        if let Some((monitors, id)) = self.monitors_handler.borrow_mut().take() {
            monitors.disconnect(id);
        }
        self.config_watch.borrow_mut().take();
        for (_, window) in self.windows.borrow_mut().drain() {
            window.discard();
        }
        for runtime in [self.pending.borrow_mut().take(), self.active.borrow_mut().take()]
            .into_iter()
            .flatten()
        {
            runtime.bridge.shutdown();
        }
        if let Some(start) = self.compositor_start.borrow_mut().take() {
            start.abort();
        }
        self.compositor.stop();
        self.styles.borrow_mut().take();
        self.hold.borrow_mut().take();
    }

    // Starts a runtime in `role` and runs boot.js, which loads the config and calls back through
    // the app's host functions (host.rs).
    fn start_runtime(self: &Rc<Self>, role: Role) {
        let quit = self.gtk_app.clone();
        let weak = Rc::downgrade(self);
        let options = Options {
            config_dir: self.config_dir.clone(),
            test_file: None,
            on_exit: Box::new(move |_| quit.quit()),
            register: Some(Box::new(move |host, bridge| host::register(host, bridge, &weak))),
            services: self.services.clone(),
        };
        let bridge = match Bridge::start(options) {
            Ok(bridge) => bridge,
            Err(e) => {
                log::error!("can't start the JS runtime: {e}");
                return self.reloaded(&Err(format!("can't start the JS runtime: {e}")));
            }
        };
        let runtime = Rc::new(Runtime {
            bridge: bridge.clone(),
            bars: Cell::new(0),
            styles: RefCell::new(None),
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

    /// Loads the config again in a new runtime; the running one stays until it loads.
    fn reload(self: &Rc<Self>) {
        if let Some(stale) = self.pending.borrow_mut().take() {
            stale.bridge.shutdown();
        }
        self.start_runtime(Role::Pending);
    }

    /// A reload asked for from outside (`msg reload`, SIGHUP). An edit the watch hasn't reported yet
    /// is in this load, so reporting it would load the config twice. The watch's own reloads don't
    /// cancel: a second file's edit right after the first must still reload.
    fn reload_requested(self: &Rc<Self>) {
        if let Some(watch) = &*self.config_watch.borrow() {
            watch.cancel_pending();
        }
        self.reload();
    }

    fn role_of(&self, bridge: &Rc<Bridge>) -> Option<(Role, Rc<Runtime>)> {
        let is = |slot: &RefCell<Option<Rc<Runtime>>>| {
            slot.borrow().as_ref().filter(|r| Rc::ptr_eq(&r.bridge, bridge)).cloned()
        };
        is(&self.active)
            .map(|r| (Role::Active, r))
            .or_else(|| is(&self.pending).map(|r| (Role::Pending, r)))
    }

    /// The pending runtime loaded: it fills the bars, and the old one is shut down.
    fn accept(&self) {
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
        self.reloaded(&Ok(()));
    }

    // Called from the failed runtime's own JS, so it's shut down once that returns.
    fn reject(&self, error: String) {
        if let Some(failed) = self.pending.borrow_mut().take() {
            glib::idle_add_local_once(move || failed.bridge.shutdown());
        }
        self.reloaded(&Err(error));
    }

    fn apply_styles(&self, runtime: &Runtime) {
        if let (Some(styles), Some((theme, base))) =
            (&*self.styles.borrow(), &*runtime.styles.borrow())
        {
            styles.configure(theme, *base);
        }
    }

    fn watch_config(&self, runtime: &Runtime) {
        if let Some(watch) = &*self.config_watch.borrow() {
            watch.watch(runtime.bridge.module_files());
        }
    }

    /// Tells the active runtime which outputs are connected; it answers with `set_bars`.
    fn send_outputs(&self) {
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
    fn place(self: &Rc<Self>, placements: &[Placement]) {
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

    fn set_content(&self, key: &str, widget: &gtk::Widget) {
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

// Pins GTK's built-in theme, so the bar looks the same on every machine and the base stylesheet
// styles one known theme (theming.md). `GTK_THEME` was taken out of the environment in `main`.
fn pin_gtk_theme() {
    if let Some(settings) = gtk::Settings::default() {
        settings.set_gtk_theme_name(Some("Default"));
    }
}
