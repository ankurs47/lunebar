// The real tray backend: a StatusNotifierHost on the session bus. It runs the watcher (which waits
// in line while another one runs), owns a host name, and registers with whichever watcher owns
// the name, again each time its owner changes. Items come from the watcher's list and its
// signals; each is followed by an `ItemProxy`. The same app listed twice (by unique and by
// well-known name) shows once.
mod bus;
mod dbusmenu;
mod item;
#[cfg(test)]
mod tests;

use std::cell::{Cell, RefCell};
use std::path::PathBuf;
use std::rc::{Rc, Weak};

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::watcher::{self, Watcher};
use super::{Backend, Item, MenuOutcome, Outcome, Request, Snapshot, icon};
use dbusmenu::Menu;
use item::{Hooks, ItemProxy};

pub struct Sni {
    connection: RefCell<Option<gio::DBusConnection>>,
    folder: PathBuf,
    watcher: RefCell<Option<Rc<Watcher>>>,
    host_name: RefCell<Option<(String, gio::OwnerId)>>,
    watcher_watch: RefCell<Option<gio::WatcherId>>,
    signals: RefCell<Option<gio::SignalSubscription>>,
    /// In order of registration.
    items: RefCell<Vec<Rc<ItemProxy>>>,
    registered: Cell<bool>,
    /// Bumped with each watcher owner, so a reply for an earlier one is dropped.
    epoch: Cell<u64>,
    on_change: RefCell<Option<Rc<dyn Fn()>>>,
    weak: Weak<Sni>,
}

impl Sni {
    /// Hosts the tray on the session bus, once it's reached; icons go to a folder of this
    /// process's under `icon::root()`, where what bars no longer running left is cleared first.
    pub fn new() -> Rc<Self> {
        let root = icon::root();
        let sni = Self::unstarted(icon::folder_of(&root, std::process::id()));
        let weak = sni.weak.clone();
        glib::spawn_future_local(async move {
            if weak.upgrade().is_none() {
                return;
            }
            let _ = crate::host::pool::run(move || icon::clear_stale(&root, icon::running)).await;
            match gio::bus_get_future(gio::BusType::Session).await {
                Ok(connection) => {
                    if let Some(sni) = weak.upgrade() {
                        sni.start(&connection);
                    }
                }
                Err(e) => log::warn!(target: "tray", "can't reach the session bus: {e}"),
            }
        });
        sni
    }

    /// Hosts the tray on `connection`: tests give a private bus.
    pub fn on(connection: &gio::DBusConnection, folder: PathBuf) -> Rc<Self> {
        let sni = Self::unstarted(folder);
        sni.start(connection);
        sni
    }

    fn unstarted(folder: PathBuf) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            connection: RefCell::default(),
            folder,
            watcher: RefCell::default(),
            host_name: RefCell::default(),
            watcher_watch: RefCell::default(),
            signals: RefCell::default(),
            items: RefCell::default(),
            registered: Cell::new(false),
            epoch: Cell::new(0),
            on_change: RefCell::default(),
            weak: weak.clone(),
        })
    }

    fn start(&self, connection: &gio::DBusConnection) {
        self.connection.replace(Some(connection.clone()));
        self.watcher.replace(Some(Watcher::start(connection)));
        self.own_host_name(connection);
        self.follow_watcher_signals(connection);
        self.follow_watcher(connection);
    }

    // Some watchers want the host to own a name of this form.
    fn own_host_name(&self, connection: &gio::DBusConnection) {
        use std::sync::atomic::{AtomicU32, Ordering};
        static NEXT: AtomicU32 = AtomicU32::new(1);
        let n = NEXT.fetch_add(1, Ordering::Relaxed);
        let name = format!("org.kde.StatusNotifierHost-{}-{n}", std::process::id());
        let id = gio::bus_own_name_on_connection(
            connection,
            &name,
            gio::BusNameOwnerFlags::NONE,
            |_, _| {},
            |_, _| {},
        );
        self.host_name.replace(Some((name, id)));
    }

    fn follow_watcher_signals(&self, connection: &gio::DBusConnection) {
        let weak = self.weak.clone();
        let subscription = connection.subscribe_to_signal(
            Some(watcher::NAME),
            Some(watcher::NAME),
            None,
            Some(watcher::PATH),
            None,
            gio::DBusSignalFlags::NONE,
            move |signal| {
                let Some(sni) = weak.upgrade() else { return };
                let id = signal.parameters.get::<(String,)>().map(|(id,)| id);
                match (signal.signal_name, id) {
                    ("StatusNotifierItemRegistered", Some(id)) => sni.add(&id),
                    ("StatusNotifierItemUnregistered", Some(id)) => sni.remove(&id),
                    _ => {}
                }
            },
        );
        self.signals.replace(Some(subscription));
    }

    fn follow_watcher(&self, connection: &gio::DBusConnection) {
        let (appeared, vanished) = (self.weak.clone(), self.weak.clone());
        let id = gio::bus_watch_name_on_connection(
            connection,
            watcher::NAME,
            gio::BusNameWatcherFlags::NONE,
            move |_, _, _| {
                if let Some(sni) = appeared.upgrade() {
                    sni.register();
                }
            },
            // Apps register again with the next watcher, which lists them afresh.
            move |_, _| {
                if let Some(sni) = vanished.upgrade() {
                    sni.epoch.set(sni.epoch.get() + 1);
                    sni.registered.set(false);
                    sni.items.borrow_mut().clear();
                    sni.changed();
                }
            },
        );
        self.watcher_watch.replace(Some(id));
    }

    // Registers as a host with the watcher that now owns the name, then lists its items. The list
    // starts empty and its reply only adds: an app registering while the reply is on its way
    // arrives by signal and must stay.
    fn register(&self) {
        let epoch = self.epoch.get() + 1;
        self.epoch.set(epoch);
        self.items.borrow_mut().clear();
        let (Some(connection), Some(host)) = (self.connection(), self.host()) else { return };
        let weak = self.weak.clone();
        glib::spawn_future_local(async move {
            let at = (watcher::NAME, watcher::PATH, watcher::NAME);
            let registered = bus::call(
                &connection,
                at,
                "RegisterStatusNotifierHost",
                Some((host,).to_variant()),
            )
            .await;
            let properties = (watcher::NAME, watcher::PATH, "org.freedesktop.DBus.Properties");
            let args = (watcher::NAME, "RegisteredStatusNotifierItems").to_variant();
            let listed = bus::call(&connection, properties, "Get", Some(args)).await;
            let Some(sni) = weak.upgrade().filter(|s| s.epoch.get() == epoch) else { return };
            if let Err(e) = &registered {
                log::warn!(target: "tray", "the watcher refused the host: {e}");
            }
            sni.registered.set(registered.is_ok());
            let ids = listed
                .ok()
                .and_then(|v| v.get::<(glib::Variant,)>())
                .map(|(v,)| crate::dbus::unboxed(v));
            for id in ids.and_then(|v| v.get::<Vec<String>>()).unwrap_or_default() {
                sni.add(&id);
            }
            sni.changed();
        });
    }

    // A new item, or one registered again (an app that recreated its object): read afresh.
    fn add(&self, id: &str) {
        if let Some(known) = self.proxy(id) {
            return known.read();
        }
        let Some(connection) = self.connection() else { return };
        let Some(proxy) = ItemProxy::new(&connection, id, self.folder.clone(), self.hooks()) else {
            log::debug!(target: "tray", "ignored the item '{id}'");
            return;
        };
        self.items.borrow_mut().push(proxy);
    }

    fn remove(&self, id: &str) {
        let before = self.items.borrow().len();
        self.items.borrow_mut().retain(|p| p.id != id);
        if self.items.borrow().len() != before {
            self.changed();
        }
    }

    fn hooks(&self) -> Hooks {
        let (changed, gone) = (self.weak.clone(), self.weak.clone());
        Hooks {
            changed: Rc::new(move || {
                if let Some(sni) = changed.upgrade() {
                    sni.changed();
                }
            }),
            gone: Rc::new(move |id| {
                if let Some(sni) = gone.upgrade() {
                    sni.remove(id);
                }
            }),
        }
    }

    fn connection(&self) -> Option<gio::DBusConnection> {
        self.connection.borrow().clone()
    }

    fn host(&self) -> Option<String> {
        self.host_name.borrow().as_ref().map(|(name, _)| name.clone())
    }

    fn proxy(&self, id: &str) -> Option<Rc<ItemProxy>> {
        self.items.borrow().iter().find(|p| p.id == id).cloned()
    }

    fn changed(&self) {
        let on_change = self.on_change.borrow().clone();
        if let Some(f) = on_change {
            f();
        }
    }
}

/// The items read so far, each app once: an item at the same owner and path as an earlier one is
/// the same app registered twice.
fn listed(items: &[Rc<ItemProxy>]) -> Vec<Item> {
    let mut seen: Vec<(String, &str)> = Vec::new();
    let mut listed = Vec::new();
    for p in items {
        let key = (p.owner().unwrap_or_else(|| p.name.clone()), p.path.as_str());
        if seen.contains(&key) {
            continue;
        }
        if let Some(item) = p.item() {
            seen.push(key);
            listed.push(item);
        }
    }
    listed
}

impl Backend for Sni {
    fn listen(&self, on_change: Rc<dyn Fn()>) {
        *self.on_change.borrow_mut() = Some(on_change);
    }

    fn snapshot(&self) -> Snapshot {
        Snapshot { available: self.registered.get(), items: listed(&self.items.borrow()) }
    }

    fn send(&self, request: Request) -> Outcome {
        let id = match &request {
            Request::Activate(id) | Request::SecondaryActivate(id) => id,
            Request::Scroll { item, .. } | Request::ClickMenu { item, .. } => item,
        };
        let Some(proxy) = self.proxy(id) else {
            return Box::pin(std::future::ready(Err("the item is gone".to_owned())));
        };
        let menu = self.menu_of(&proxy);
        Box::pin(async move {
            match request {
                Request::Activate(_) => proxy.call("Activate", (0i32, 0i32).to_variant()).await,
                // Ayatana items have their own method for it.
                Request::SecondaryActivate(_) => {
                    let standard = proxy.call("SecondaryActivate", (0i32, 0i32).to_variant()).await;
                    match standard {
                        Err(_) => {
                            proxy.call("XAyatanaSecondaryActivate", (0u32,).to_variant()).await
                        }
                        ok => ok,
                    }
                }
                Request::Scroll { delta, vertical, .. } => {
                    let orientation = if vertical { "vertical" } else { "horizontal" };
                    proxy.call("Scroll", (delta, orientation).to_variant()).await
                }
                Request::ClickMenu { entry, .. } => {
                    menu.ok_or("it has no menu")?.click(entry).await
                }
            }
        })
    }

    fn menu(&self, item: &str, parent: i32) -> MenuOutcome {
        let menu = self.proxy(item).and_then(|p| self.menu_of(&p));
        let folder = self.folder.clone();
        Box::pin(async move {
            match menu {
                Some(menu) => menu.entries(parent, folder).await,
                None => Err("it has no menu".to_owned()),
            }
        })
    }
}

impl Sni {
    fn menu_of(&self, proxy: &ItemProxy) -> Option<Menu> {
        Some(Menu {
            connection: self.connection()?,
            name: proxy.name.clone(),
            path: proxy.menu_path()?,
        })
    }
}

impl Drop for Sni {
    fn drop(&mut self) {
        if let Some(id) = self.watcher_watch.take() {
            gio::bus_unwatch_name(id);
        }
        if let Some((_, id)) = self.host_name.take() {
            gio::bus_unown_name(id);
        }
    }
}
