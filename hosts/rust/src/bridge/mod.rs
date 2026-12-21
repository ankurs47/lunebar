// The bridge (architecture.md, "The bridge"): one runtime's engine, the handles JS holds, and the
// host functions over them. Rust reaches JS only through `deliver`, which queues while JS runs
// (re-entry) and dispatches otherwise; host closures hold a `Weak<Bridge>`, so the runtime never
// keeps its bridge alive.
pub(crate) mod bindings;
mod calls;
mod core;
mod dbus;
mod guards;
mod handles;
mod io;
mod ipc;
mod services;
mod time;
pub(crate) mod ui;

use std::cell::RefCell;
use std::path::PathBuf;
use std::rc::{Rc, Weak};

use crate::embedded;
#[cfg(test)]
use crate::engine::MemoryUsage;
use crate::engine::{Delivery, Engine, Host, JsEngine, JsError, ModuleLoader, Uncaught};
use crate::host::net::http::Http;
use crate::host::secrets::keyring::Keyring;
use crate::platform::dbus::Buses;
use crate::services::Services;
use crate::ui::icons::apps::Apps;
use crate::value::{Args, HostError, Value};
pub use calls::{Events, add_async, add_opening, add_subscription};
pub(crate) use guards::Widget;
pub use handles::{Handle, Handles, Resource};
pub use ipc::Kind as IpcKind;
pub(crate) use ui::unparent;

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
    /// The installed desktop applications, which outlive runtimes.
    pub apps: Rc<Apps>,
    /// The process's HTTP session, whose cache and holds outlive runtimes.
    pub http: Rc<Http>,
    /// Where `bar.secret` looks before the secrets folder; none for tests and `lunebar check`.
    pub keyring: Option<Rc<dyn Keyring>>,
}

pub struct Bridge {
    host: Rc<Host>,
    engine: RefCell<Option<Rc<Engine>>>,
    handles: Handles,
    /// `bar.dbus`'s buses; a test points them at a private one.
    buses: Buses,
    options: Options,
    tracked: RefCell<Vec<String>>,
    icons: ui::Icons,
    pictures: ui::Pictures,
    ipc: Rc<ipc::IpcHandlers>,
}

impl Bridge {
    /// A runtime with Lunebar's host functions installed and nothing imported yet.
    pub fn start(mut options: Options) -> Result<Rc<Self>, JsError> {
        let register = options.register.take();
        let bridge = Rc::new_cyclic(|weak: &Weak<Bridge>| {
            let host = Host::new(ModuleLoader::new(embedded::FILES), report_uncaught);
            register_functions(&host, weak);
            if let Some(register) = register {
                register(&host, weak);
            }
            Self {
                host: Rc::new(host),
                engine: RefCell::new(None),
                handles: Handles::default(),
                buses: Buses::default(),
                icons: ui::Icons::new(options.config_dir.join("icons")),
                options,
                pictures: ui::Pictures::default(),
                tracked: RefCell::default(),
                ipc: Rc::default(),
            }
        });
        let engine = Engine::new(bridge.host.clone())?;
        *bridge.engine.borrow_mut() = Some(Rc::new(engine));
        Ok(bridge)
    }

    pub(crate) fn handles(&self) -> &Handles {
        &self.handles
    }

    pub(crate) fn buses(&self) -> &Buses {
        &self.buses
    }

    pub(crate) fn services(&self) -> &Rc<Services> {
        &self.options.services
    }

    pub(crate) fn apps(&self) -> &Rc<Apps> {
        &self.options.apps
    }

    // The engine, cloned out so no borrow of the cell is held while JS runs: JS may call back into
    // `deliver` or `shutdown`.
    fn engine(&self) -> Option<Rc<Engine>> {
        self.engine.borrow().clone()
    }

    pub fn import(&self, specifier: &str) -> Result<(), JsError> {
        match self.engine() {
            Some(engine) => engine.import(specifier),
            None => Err(JsError::plain("the runtime has shut down")),
        }
    }

    /// Calls a JS callback: queued while JS runs, so a GTK signal emitted during a host call runs
    /// before that call returns; dropped after shutdown.
    pub fn deliver(&self, delivery: Delivery) {
        if self.host.is_running() {
            self.host.queue(delivery);
        } else if let Some(engine) = self.engine() {
            engine.dispatch(delivery);
        }
    }

    /// Drops the dispatch function, frees every handle, then drops the runtime (architecture.md).
    /// Safe to call again, and from JS: the engine goes once that entry returns.
    pub fn shutdown(&self) {
        // The dispatch function goes first, so a signal fired by a widget being freed reaches no
        // JS; the runtime itself is dropped last, as `engine` goes out of scope.
        let engine = self.engine.borrow_mut().take();
        if let Some(engine) = &engine {
            engine.shutdown();
        }
        self.handles.free_all();
        self.ipc.abandon();
    }

    #[cfg(test)]
    pub fn memory(&self) -> Option<MemoryUsage> {
        self.engine().map(|engine| engine.memory())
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

/// Adds Lunebar's host functions.
pub(crate) fn register_functions(host: &Host, weak: &Weak<Bridge>) {
    core::register(host, weak);
    time::register(host, weak);
    io::register(host, weak);
    dbus::register(host, weak);
    services::register(host, weak);
    ui::widgets::register(host, weak);
    ui::geometry::register(host, weak);
    ui::icons::register(host, weak);
    ipc::register(host, weak);
}

fn report_uncaught(what: Uncaught, error: JsError) {
    let what = match what {
        Uncaught::Callback => "a callback threw",
        Uncaught::Job => "a promise job threw",
        Uncaught::Rejection => "a promise nobody handled rejected",
    };
    crate::platform::log::console(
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

impl Drop for Bridge {
    fn drop(&mut self) {
        self.shutdown();
    }
}

#[cfg(test)]
mod tests {
    use std::cell::Cell;

    use gtk::prelude::*;
    use gtk::{gio, glib};

    use super::guards::Token;
    use super::*;
    use crate::services::compositor::Compositor;
    use crate::testing::{self, TempDir};

    fn start(register: Option<Register>) -> (Rc<Bridge>, TempDir) {
        let dir = testing::temp_dir();
        let bridge = Bridge::start(Options {
            config_dir: dir.path().to_owned(),
            test_file: None,
            on_exit: Box::new(|_| {}),
            register,
            services: Services::new(Compositor::new("generic", |_| None)),
            apps: Apps::new(),
            http: Http::new(None),
            keyring: None,
        })
        .expect("a runtime");
        (bridge, dir)
    }

    fn module(dir: &TempDir, source: &str) -> String {
        let path = dir.path().join("m.js");
        std::fs::write(&path, source).expect("a module");
        format!("file://{}", path.display())
    }

    #[test]
    fn js_may_shut_its_own_runtime_down() {
        testing::on_main_context(|| {
            let register: Register = Box::new(|host, weak| {
                add(host, weak, "stop", |bridge, _| {
                    bridge.shutdown();
                    Ok(Value::Null)
                });
            });
            let (bridge, dir) = start(Some(register));
            let file = module(&dir, "__host.stop();");
            assert!(bridge.import(&file).is_ok());
            assert!(bridge.memory().is_none(), "the engine went when the entry returned");
            assert!(bridge.import(&file).is_err());
        });
    }

    #[test]
    fn shutting_down_twice_is_harmless() {
        testing::on_main_context(|| {
            let (bridge, _dir) = start(None);
            bridge.shutdown();
            bridge.shutdown();
            bridge.deliver(Delivery::new(1, "event", Value::Null));
        });
    }

    #[test]
    fn dropping_the_bridge_frees_its_handles() {
        testing::on_main_context(|| {
            let (bridge, _dir) = start(None);
            let token = gio::Cancellable::new();
            bridge.handles.insert(Handle::new(Token(token.clone())));
            drop(bridge);
            assert!(token.is_cancelled());
        });
    }

    #[test]
    fn host_functions_drop_with_the_runtime() {
        testing::on_main_context(|| {
            let held = Rc::new(Cell::new(0));
            let weak = Rc::downgrade(&held);
            let register: Register = Box::new(move |host, _| {
                host.add("hold", move |_| Ok(Value::from(held.get())));
            });
            let (bridge, _dir) = start(Some(register));
            assert!(weak.upgrade().is_some());
            bridge.shutdown();
            assert!(weak.upgrade().is_none(), "freed with the engine, not with the bridge");
        });
    }

    #[test]
    fn an_opening_canceled_as_it_opens_is_released() {
        testing::on_main_context(|| {
            let (opened, owner) = (gio::Cancellable::new(), gio::Cancellable::new());
            let (handle, token) = (opened.clone(), owner.clone());
            let register: Register = Box::new(move |host, weak| {
                add_opening(host, weak, "open", move |_, _, _, _| {
                    let (handle, token) = (Handle::new(Token(handle.clone())), token.clone());
                    // The owner goes as the opening finishes.
                    Ok(async move {
                        token.cancel();
                        Ok(handle)
                    })
                });
            });
            let (bridge, dir) = start(Some(register));
            let token = bridge.handles.insert(Handle::new(Token(owner)));
            let file = module(&dir, &format!("__host.open({token}, 1);"));
            bridge.import(&file).expect("the module runs");
            let context = glib::MainContext::default();
            while context.iteration(false) {}
            assert!(opened.is_cancelled(), "released, not just dropped");
            assert_eq!(bridge.handles.len(), 1, "only the owner's token is left");
        });
    }

    #[test]
    fn a_request_gets_its_owners_token_and_ends_when_it_is_cancelled() {
        testing::on_main_context(|| {
            let (owner, seen) = (gio::Cancellable::new(), Rc::new(RefCell::new(None)));
            let captured = Rc::new(RefCell::new(None));
            let guard_slot = captured.clone();
            let slot = seen.clone();
            let register: Register = Box::new(move |host, weak| {
                add_async(host, weak, "wait", move |_, _, cancel| {
                    *slot.borrow_mut() = Some(cancel.clone());
                    let guard = Rc::new(());
                    *guard_slot.borrow_mut() = Some(Rc::downgrade(&guard));
                    Ok(async move {
                        let _held = guard;
                        std::future::pending::<Result<Value, HostError>>().await
                    })
                });
            });
            let (bridge, dir) = start(Some(register));
            let token = bridge.handles.insert(Handle::new(Token(owner.clone())));
            let file = module(&dir, &format!("__host.wait({token}, 1);"));
            bridge.import(&file).expect("the module runs");
            assert_eq!(bridge.handles.len(), 2, "the token and the call");
            let given = seen.borrow().clone().expect("the handler ran");
            assert!(!given.is_cancelled());
            owner.cancel();
            assert!(given.is_cancelled(), "it is the owner's token");
            let context = glib::MainContext::default();
            while context.iteration(false) {}
            assert_eq!(bridge.handles.len(), 1, "the call ended, only the token is left");
            let weak = captured.borrow().clone().expect("the handler ran");
            assert!(weak.upgrade().is_none(), "what the call held was freed");
        });
    }
}
