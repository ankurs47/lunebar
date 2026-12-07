// One StatusNotifierItem followed by the host: its properties read whole, again after any signal
// it sends (apps send `NewIcon`, `NewStatus`, ... rather than `PropertiesChanged`, and gio's
// property cache would miss them), at most once per `SETTLE` since some animate their icon. It
// follows its bus name's owner itself, since not every watcher reports an item going.
use std::cell::{Cell, RefCell};
use std::path::PathBuf;
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::{gio, glib};

use super::bus::{self, Props};
use crate::tray::convert;
use crate::tray::{Item, icon};

/// How long changes are gathered before the properties are read again.
const SETTLE: Duration = Duration::from_millis(100);

/// How long a bus name may be without an owner before its item goes: some apps flicker.
const GRACE: Duration = Duration::from_millis(500);

/// What the item tells the host: a change, or that its bus name went.
pub struct Hooks {
    pub changed: Rc<dyn Fn()>,
    pub gone: Rc<dyn Fn(&str)>,
}

pub struct ItemProxy {
    pub id: String,
    pub name: String,
    pub path: String,
    connection: gio::DBusConnection,
    folder: PathBuf,
    iface: Cell<Option<&'static str>>,
    props: RefCell<Props>,
    item: RefCell<Option<Item>>,
    /// The unique name behind `name`, once known.
    owner: RefCell<Option<String>>,
    /// Bumped by each read, so only the latest lands.
    generation: Cell<u64>,
    refresh: RefCell<Option<glib::SourceId>>,
    /// Running while the bus name has no owner.
    grace: RefCell<Option<glib::SourceId>>,
    signals: RefCell<Option<gio::SignalSubscription>>,
    watch: RefCell<Option<gio::WatcherId>>,
    hooks: Hooks,
    weak: Weak<ItemProxy>,
}

impl ItemProxy {
    pub fn new(
        connection: &gio::DBusConnection,
        id: &str,
        folder: PathBuf,
        hooks: Hooks,
    ) -> Option<Rc<Self>> {
        let (name, path) = crate::tray::registry::split(id)?;
        let proxy = Rc::new_cyclic(|weak| Self {
            id: id.to_owned(),
            name,
            path,
            connection: connection.clone(),
            folder,
            iface: Cell::new(None),
            props: RefCell::default(),
            item: RefCell::default(),
            owner: RefCell::default(),
            generation: Cell::new(0),
            refresh: RefCell::default(),
            grace: RefCell::default(),
            signals: RefCell::default(),
            watch: RefCell::default(),
            hooks,
            weak: weak.clone(),
        });
        proxy.follow_signals();
        proxy.follow_owner();
        proxy.read();
        Some(proxy)
    }

    /// The item, once its properties have been read.
    pub fn item(&self) -> Option<Item> {
        self.item.borrow().clone()
    }

    pub fn owner(&self) -> Option<String> {
        self.owner.borrow().clone()
    }

    pub fn menu_path(&self) -> Option<String> {
        convert::menu_path(&|name: &str| self.props.borrow().get(name).cloned())
    }

    /// Calls one of the item's own methods.
    pub async fn call(&self, method: &str, args: glib::Variant) -> Result<(), String> {
        let iface = self.iface.get().unwrap_or(bus::ITEM_IFACES[0]);
        let at = (self.name.as_str(), self.path.as_str(), iface);
        bus::call(&self.connection, at, method, Some(args)).await.map(drop)
    }

    // Any signal from the item's object, whichever interface: re-read soon.
    fn follow_signals(&self) {
        let weak = self.weak.clone();
        let subscription = self.connection.subscribe_to_signal(
            Some(&self.name),
            None,
            None,
            Some(&self.path),
            None,
            gio::DBusSignalFlags::NONE,
            move |_| {
                if let Some(p) = weak.upgrade() {
                    p.changed();
                }
            },
        );
        self.signals.replace(Some(subscription));
    }

    fn follow_owner(&self) {
        let (appeared, vanished) = (self.weak.clone(), self.weak.clone());
        let id = gio::bus_watch_name_on_connection(
            &self.connection,
            &self.name,
            gio::BusNameWatcherFlags::NONE,
            move |_, _, owner| {
                if let Some(p) = appeared.upgrade() {
                    if let Some(source) = p.grace.take() {
                        source.remove();
                    }
                    p.owner.replace(Some(owner.to_owned()));
                    (p.hooks.changed)();
                }
            },
            move |_, _| {
                if let Some(p) = vanished.upgrade() {
                    p.owner_vanished();
                }
            },
        );
        self.watch.replace(Some(id));
    }

    fn owner_vanished(&self) {
        if self.grace.borrow().is_some() {
            return;
        }
        let weak = self.weak.clone();
        let source = glib::timeout_add_local_once(GRACE, move || {
            if let Some(p) = weak.upgrade() {
                p.grace.replace(None);
                (p.hooks.gone)(&p.id);
            }
        });
        self.grace.replace(Some(source));
    }

    fn changed(&self) {
        if self.refresh.borrow().is_some() {
            return;
        }
        let weak = self.weak.clone();
        let source = glib::timeout_add_local_once(SETTLE, move || {
            if let Some(p) = weak.upgrade() {
                p.refresh.replace(None);
                p.read();
            }
        });
        self.refresh.replace(Some(source));
    }

    /// Reads the properties again.
    pub fn read(&self) {
        let generation = self.generation.get() + 1;
        self.generation.set(generation);
        let weak = self.weak.clone();
        let (connection, name, path) =
            (self.connection.clone(), self.name.clone(), self.path.clone());
        let known = self.iface.get();
        glib::spawn_future_local(async move {
            let read = bus::item_properties(&connection, &name, &path, known).await;
            let Some(p) = weak.upgrade().filter(|p| p.generation.get() == generation) else {
                return;
            };
            match read {
                Ok((iface, props)) => p.got(iface, props, generation).await,
                // Electron hides its object and keeps its bus name: an item with nothing left to
                // read is gone. A timeout may pass, so it isn't.
                Err(e) if e.timed_out => {
                    log::debug!(target: "tray", "{} didn't answer: {}", p.id, e.message)
                }
                Err(e) => {
                    log::debug!(target: "tray", "dropped the item {}: {}", p.id, e.message);
                    (p.hooks.gone)(&p.id);
                }
            }
        });
    }

    // Takes the properties, then resolves the icon off the main thread.
    async fn got(&self, iface: &'static str, props: Props, generation: u64) {
        self.iface.set(Some(iface));
        let get = |name: &str| props.get(name).cloned();
        let source = convert::icon_source(&get);
        let in_theme = source.name.as_deref().is_some_and(in_theme);
        let folder = self.folder.clone();
        let icon = crate::host::pool::run(move || icon::resolve(&source, in_theme, &folder))
            .await
            .unwrap_or(None);
        if self.generation.get() != generation {
            return;
        }
        self.item.replace(Some(convert::item(&self.id, &get, icon)));
        self.props.replace(props);
        (self.hooks.changed)();
    }
}

// Whether the icon theme has `name`; never without a display.
fn in_theme(name: &str) -> bool {
    gtk::is_initialized()
        && gtk::gdk::Display::default()
            .is_some_and(|d| gtk::IconTheme::for_display(&d).has_icon(name))
}

impl Drop for ItemProxy {
    fn drop(&mut self) {
        if let Some(id) = self.watch.take() {
            gio::bus_unwatch_name(id);
        }
        for source in [self.refresh.take(), self.grace.take()].into_iter().flatten() {
            source.remove();
        }
    }
}
