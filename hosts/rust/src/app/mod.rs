// The running bar (architecture.md, "Reload and errors"): GTK's application, the styles, the bar
// windows, and the JS runtimes that fill them. A config change loads the config in a new runtime;
// if it loads, the bars swap to it and the old runtime is shut down, else the old one keeps
// running (runtime.rs). Windows and services outlive runtimes (bars.rs); lifecycle.rs starts and
// stops it all.
mod bars;
mod commands;
mod edit_errors;
mod hides;
mod host;
mod lifecycle;
mod outputs;
mod reload;
mod runtime;
pub mod styles;
pub mod windows;

use std::cell::{Cell, RefCell};
use std::collections::HashMap;
use std::path::PathBuf;
use std::rc::Rc;
use std::time::Instant;

use futures_channel::oneshot;
use gtk::{gio, glib};

use crate::host::files::FileWatch;
use crate::host::net::http::Http;
use crate::ipc::Paths;
use crate::ipc::lock::InstanceLock;
use crate::ipc::server::Server;
use crate::platform::dbus::notifier::DesktopNotifier;
use crate::platform::guard::Handlers;
use crate::services::Services;
use crate::services::compositor::{self, Compositor};
use crate::ui::icons::apps::Apps;
use edit_errors::EditErrors;
use hides::Hides;
pub use lifecycle::run;
use reload::ReloadState;
use runtime::{Role, Runtime};
use styles::Styles;
use windows::BarWindow;

/// How the bar was started.
pub struct Settings {
    pub config_dir: PathBuf,
    pub paths: Paths,
    /// `--replace`: quit the bar running on this display first.
    pub replace: bool,
    /// The `--log-level` spec in force, for `lunebar msg info`.
    pub log_level: String,
}

pub struct App {
    gtk_app: gtk::Application,
    config_dir: PathBuf,
    windows: RefCell<HashMap<String, BarWindow>>,
    runtimes: RefCell<ReloadState<Rc<Runtime>>>,
    styles: RefCell<Option<Styles>>,
    compositor: Rc<Compositor>,
    services: Rc<Services>,
    apps: Rc<Apps>,
    http: Rc<Http>,
    // Starts the compositor, then the first runtime; cancelled by shutdown.
    compositor_start: RefCell<Option<glib::JoinHandle<()>>>,
    config_watch: RefCell<Option<FileWatch>>,
    // Keeps the application running while no window is open (every output unplugged).
    hold: RefCell<Option<gio::ApplicationHoldGuard>>,
    sources: RefCell<Vec<glib::SourceId>>,
    monitors_handler: RefCell<Option<Handlers<gio::ListModel>>>,
    // One per monitor in the list, for its connector name arriving after it does.
    connector_handlers: RefCell<Vec<Handlers<gtk::gdk::Monitor>>>,
    warned_no_match: Cell<bool>,
    hides: RefCell<Hides>,
    warned_no_fullscreen: Cell<bool>,
    // The socket `lunebar msg` reaches, and the lock that makes this the display's one bar.
    socket: PathBuf,
    server: RefCell<Option<Server>>,
    _lock: InstanceLock,
    reload_waiters: RefCell<Vec<oneshot::Sender<Result<(), String>>>>,
    // `msg quit` arrived: quit once its reply is written.
    quitting: Cell<bool>,
    started: Instant,
    log_level: String,
    edit_errors: Rc<EditErrors>,
}

impl App {
    fn new(gtk_app: gtk::Application, settings: Settings, lock: InstanceLock) -> Rc<Self> {
        let var = |v: &str| std::env::var(v).ok();
        let compositor = Compositor::new(&compositor::choose(var), var);
        Rc::new(Self {
            gtk_app,
            config_dir: settings.config_dir,
            windows: RefCell::default(),
            runtimes: RefCell::default(),
            styles: RefCell::default(),
            services: Services::new(compositor.clone()),
            apps: Apps::new(),
            http: Http::new(Some(&glib::user_cache_dir().join("lunebar/http"))),
            compositor,
            compositor_start: RefCell::default(),
            config_watch: RefCell::default(),
            hold: RefCell::default(),
            sources: RefCell::default(),
            monitors_handler: RefCell::default(),
            connector_handlers: RefCell::default(),
            warned_no_match: Cell::new(false),
            hides: RefCell::default(),
            warned_no_fullscreen: Cell::new(false),
            socket: settings.paths.socket,
            server: RefCell::default(),
            _lock: lock,
            reload_waiters: RefCell::default(),
            quitting: Cell::new(false),
            started: Instant::now(),
            log_level: settings.log_level,
            edit_errors: EditErrors::new(Rc::new(DesktopNotifier::session())),
        })
    }
}
