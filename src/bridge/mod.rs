// The bridge (architecture.md, "The bridge"): one runtime's engine, the handles JS holds, and the
// host functions over them. Rust reaches JS only through `deliver`, which queues while JS runs
// (re-entry) and dispatches otherwise; host closures hold a `Weak<Bridge>`, so the runtime never
// keeps its bridge alive.
mod calls;
mod containers;
mod core;
mod dbus;
mod entries;
mod events;
mod geometry;
mod handles;
mod icons;
mod io;
mod ipc;
mod methods;
mod pictures;
mod properties;
mod services;
mod testing;
mod time;
mod widgets;

use std::cell::RefCell;
use std::path::PathBuf;
use std::rc::{Rc, Weak};

use crate::embedded;
use crate::engine::{
    Args, Delivery, Engine, Host, HostError, JsEngine, JsError, MemoryUsage, ModuleLoader,
    Uncaught, Value,
};
use crate::host::buses::Buses;
use crate::host::http::Http;
use crate::host::keyring::Keyring;
use crate::services::Services;
pub use calls::{Events, add_async, add_opening, add_subscription};
pub use containers::unparent;
pub use handles::{Handle, Handles};
pub use ipc::Kind as IpcKind;

/// Adds an embedder's own host functions to a runtime as it starts.
pub type Register = Box<dyn FnOnce(&Host, &Weak<Bridge>)>;

/// What a runtime is started with.
pub struct Options {
    /// The config folder.
    pub config_dir: PathBuf,
    /// The module `lunebar --test` runs, instead of a config.
    pub test_file: Option<PathBuf>,
    /// Called by JS's `host.exit(code)`.
    pub on_exit: Box<dyn Fn(i32)>,
    /// Adds the embedder's own host functions (the app's: bars, styles, reload).
    pub register: Option<Register>,
    /// The process's built-in services, which outlive runtimes.
    pub services: Rc<Services>,
    /// The process's HTTP session, whose cache and holds outlive runtimes.
    pub http: Rc<Http>,
    /// Where `bar.secret` looks before the secrets folder; none for tests and `lunebar check`.
    pub keyring: Option<Rc<dyn Keyring>>,
}

pub struct Bridge {
    host: Rc<Host>,
    engine: RefCell<Option<Engine>>,
    handles: Handles,
    /// `bar.dbus`'s buses; a test points them at a private one.
    buses: Buses,
    options: Options,
    tracked: RefCell<Vec<String>>,
    icons: icons::Icons,
    pictures: pictures::Pictures,
    ipc: Rc<ipc::IpcHandlers>,
}

impl Bridge {
    /// A runtime with Lunebar's host functions installed and nothing imported yet.
    pub fn start(mut options: Options) -> Result<Rc<Self>, JsError> {
        let register = options.register.take();
        let bridge = Rc::new_cyclic(|weak: &Weak<Bridge>| {
            let host = Host::new(ModuleLoader::new(embedded::FILES), report_uncaught);
            register_functions(&host, weak, options.test_file.is_some());
            if let Some(register) = register {
                register(&host, weak);
            }
            Self {
                host: Rc::new(host),
                engine: RefCell::new(None),
                handles: Handles::default(),
                buses: Buses::default(),
                icons: icons::Icons::new(options.config_dir.join("icons")),
                options,
                pictures: pictures::Pictures::default(),
                tracked: RefCell::default(),
                ipc: Rc::default(),
            }
        });
        let engine = Engine::new(bridge.host.clone())?;
        *bridge.engine.borrow_mut() = Some(engine);
        Ok(bridge)
    }

    pub fn import(&self, specifier: &str) -> Result<(), JsError> {
        match &*self.engine.borrow() {
            Some(engine) => engine.import(specifier),
            None => Err(JsError::plain("the runtime has shut down")),
        }
    }

    /// Calls a JS callback: queued while JS runs, so a GTK signal emitted during a host call runs
    /// before that call returns; dropped after shutdown.
    pub fn deliver(&self, delivery: Delivery) {
        if self.host.is_running() {
            self.host.queue(delivery);
        } else if let Some(engine) = &*self.engine.borrow() {
            engine.dispatch(delivery);
        }
    }

    /// Frees every handle, then the dispatch function, then the runtime (architecture.md).
    pub fn shutdown(&self) {
        self.handles.free_all();
        self.ipc.abandon();
        if let Some(engine) = self.engine.borrow_mut().take() {
            engine.shutdown();
        }
    }

    pub fn memory(&self) -> Option<MemoryUsage> {
        self.engine.borrow().as_ref().map(JsEngine::memory)
    }

    /// The files to watch for reload: `init.js` (even when missing), every config module the
    /// engine loaded, and files the JS layer tracked, each once.
    pub fn module_files(&self) -> Vec<String> {
        let init = self.options.config_dir.join("init.js").to_string_lossy().into_owned();
        let mut files = vec![init];
        for path in
            self.host.modules.loaded().into_iter().chain(self.tracked.borrow().iter().cloned())
        {
            if !files.contains(&path) {
                files.push(path);
            }
        }
        files
    }
}

/// Adds Lunebar's host functions, and with `testing` those for `lunebar --test`.
pub(crate) fn register_functions(host: &Host, weak: &Weak<Bridge>, testing: bool) {
    core::register(host, weak);
    time::register(host, weak);
    io::register(host, weak);
    dbus::register(host, weak);
    services::register(host, weak);
    widgets::register(host, weak);
    geometry::register(host, weak);
    icons::register(host, weak);
    ipc::register(host, weak);
    if testing {
        testing::register(host, weak);
    }
}

fn report_uncaught(what: Uncaught, error: JsError) {
    let what = match what {
        Uncaught::Callback => "a callback threw",
        Uncaught::Job => "a promise job threw",
        Uncaught::Rejection => "a promise nobody handled rejected",
    };
    crate::log::console(
        log::Level::Error,
        "config",
        None,
        error.file.as_deref(),
        error.line,
        &format!("{what}: {error}"),
    );
}

/// Adds a host function that needs the bridge and answers at once.
pub fn add(
    host: &Host,
    weak: &Weak<Bridge>,
    name: &'static str,
    f: impl Fn(&Rc<Bridge>, Args) -> Result<Value, HostError> + 'static,
) {
    let weak = weak.clone();
    host.add(name, move |args| {
        let bridge =
            weak.upgrade().ok_or_else(|| HostError::failed("the runtime has shut down"))?;
        f(&bridge, args)
    });
}
