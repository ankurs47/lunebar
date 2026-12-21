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
use super::{ActivateOutcome, Backend, Item, MenuOutcome, Outcome, Request, Snapshot, icon};
use crate::platform::dbus::{self, Bus, NameOwner, NameWatch, Object};
use crate::platform::guard::Tasks;
use crate::platform::io::pool;
use crate::services::core::source::{Notifier, Source};
use dbusmenu::Menu;
use item::{Hooks, ItemProxy};

pub struct Sni {
    connection: RefCell<Option<gio::DBusConnection>>,
    folder: PathBuf,
    root: PathBuf,
    watcher: RefCell<Option<Rc<Watcher>>>,
    host_name: RefCell<Option<(String, NameOwner)>>,
    watcher_watch: RefCell<Option<NameWatch>>,
    signals: RefCell<Option<gio::SignalSubscription>>,
    /// In order of registration.
    items: RefCell<Vec<Rc<ItemProxy>>>,
    registered: Cell<bool>,
    /// Connecting to the bus, which `follow(false)` abandons.
    connecting: Tasks,
    /// Registering with the watcher and listing its items; the next watcher owner, or none,
    /// abandons it.
    registering: Tasks,
    following: Cell<bool>,
    bus: Bus,
    notifier: Notifier,
    weak: Weak<Sni>,
}

impl Sni {
    /// A host of the tray on `bus`, which it joins once followed; icons go to a folder of this
    /// process's under `icon::root()`, where what bars no longer running left is cleared first.
    pub fn new(bus: Bus) -> Rc<Self> {
        let root = icon::root();
        let folder = icon::folder_of(&root, std::process::id());
        Self::unstarted(bus, root, folder)
    }

    /// Hosts the tray on `connection` at once, with icons under `root` as the bar lays them out:
    /// tests give a private bus.
    #[cfg(test)]
    pub fn on(connection: &gio::DBusConnection, root: PathBuf) -> Rc<Self> {
        let folder = icon::folder_of(&root, std::process::id());
        let sni = Self::unstarted(Bus::Given(connection.clone()), root, folder);
        sni.following.set(true);
        sni.start(connection);
        sni
    }

    // `root` is where `connect` clears what bars no longer running left.
    fn unstarted(bus: Bus, root: PathBuf, folder: PathBuf) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            connection: RefCell::default(),
            folder,
            root,
            bus,
            connecting: Tasks::default(),
            following: Cell::new(false),
            watcher: RefCell::default(),
            host_name: RefCell::default(),
            watcher_watch: RefCell::default(),
            signals: RefCell::default(),
            items: RefCell::default(),
            registered: Cell::new(false),
            registering: Tasks::default(),
            notifier: Notifier::default(),
            weak: weak.clone(),
        })
    }

    // Clears what bars no longer running left, then joins the bus.
    fn connect(&self) {
        let (weak, bus, root) = (self.weak.clone(), self.bus.clone(), self.root.clone());
        self.connecting.spawn(|cancel| async move {
            let _ = pool::run(move || icon::clear_stale(&root, icon::running)).await;
            match bus.connect_until(&cancel).await {
                Ok(connection) => {
                    if let Some(sni) = weak.upgrade() {
                        sni.start(&connection);
                    }
                }
                Err(e) => {
                    log::warn!(target: "tray", "can't reach the session bus: {e}");
                    // Not retried: the service follows for good. A retry belongs to #371.
                }
            }
        });
    }

    // Leaves the bus: the watcher it ran, the host name and the items go with it.
    fn stop(&self) {
        self.connecting.abort_all();
        self.registering.abort_all();
        self.signals.take();
        self.watcher_watch.take();
        self.host_name.take();
        self.watcher.take();
        self.connection.take();
        self.items.borrow_mut().clear();
        self.registered.set(false);
        self.notifier.notify();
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
        let owner = NameOwner::new(connection, &name, |_| {});
        self.host_name.replace(Some((name, owner)));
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
        let weak = self.weak.clone();
        let watch = NameWatch::new(connection, watcher::NAME, move |owner| {
            let Some(sni) = weak.upgrade() else { return };
            match owner {
                Some(_) => sni.register(),
                None => sni.watcher_vanished(),
            }
        });
        self.watcher_watch.replace(Some(watch));
    }

    // Apps register again with the next watcher, which lists them afresh.
    fn watcher_vanished(&self) {
        self.registering.abort_all();
        self.registered.set(false);
        self.items.borrow_mut().clear();
        self.notifier.notify();
    }

    // Registers as a host with the watcher that now owns the name, then lists its items. The list
    // starts empty and its reply only adds: an app registering while the reply is on its way
    // arrives by signal and must stay.
    fn register(&self) {
        self.registering.abort_all();
        self.items.borrow_mut().clear();
        let (Some(connection), Some(host)) = (self.connection(), self.host()) else { return };
        let weak = self.weak.clone();
        self.registering.spawn(|_| async move {
            let at = |iface| Object { name: watcher::NAME, path: watcher::PATH, iface };
            let register = "RegisterStatusNotifierHost";
            let args = Some((host,).to_variant());
            let registered = bus::call(&connection, at(watcher::NAME), register, args).await;
            let properties = at(dbus::PROPERTIES);
            let args = (watcher::NAME, "RegisteredStatusNotifierItems").to_variant();
            let listed = bus::call(&connection, properties, "Get", Some(args)).await;
            let Some(sni) = weak.upgrade() else { return };
            if let Err(e) = &registered {
                log::warn!(target: "tray", "the watcher refused the host: {e}");
            }
            sni.registered.set(registered.is_ok());
            let ids =
                listed.ok().and_then(|v| v.get::<(glib::Variant,)>()).map(|(v,)| dbus::unboxed(v));
            for id in ids.and_then(|v| v.get::<Vec<String>>()).unwrap_or_default() {
                sni.add(&id);
            }
            sni.notifier.notify();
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
            self.notifier.notify();
        }
    }

    fn hooks(&self) -> Hooks {
        let (changed, gone) = (self.weak.clone(), self.weak.clone());
        Hooks {
            changed: Rc::new(move || {
                if let Some(sni) = changed.upgrade() {
                    sni.notifier.notify();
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

impl Source for Sni {
    type Snapshot = Snapshot;
    type Follow = bool;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.notifier.listen(on_change);
    }

    // The host joins the bus while followed: apps registered with it lose their items when it
    // stops, so the service follows for good.
    fn follow(&self, follow: bool) {
        if self.following.replace(follow) == follow {
            return;
        }
        match follow {
            true => self.connect(),
            false => self.stop(),
        }
    }

    fn snapshot(&self) -> Snapshot {
        Snapshot { available: self.registered.get(), items: listed(&self.items.borrow()) }
    }
}

impl Backend for Sni {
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

    fn activate(&self, item: &str) -> ActivateOutcome {
        let Some(proxy) = self.proxy(item) else {
            return Box::pin(std::future::ready(Err("the item is gone".to_owned())));
        };
        Box::pin(async move { proxy.call_if_known("Activate", (0i32, 0i32).to_variant()).await })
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
