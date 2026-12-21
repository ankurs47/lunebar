// One StatusNotifierItem followed by the host: its properties read whole, again after any signal
// it sends (apps send `NewIcon`, `NewStatus`, ... rather than `PropertiesChanged`, and gio's
// property cache would miss them), at most once per `SETTLE` since some animate their icon. It
// follows its bus name's owner itself, since not every watcher reports an item going.
use std::cell::{Cell, RefCell};
use std::path::PathBuf;
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::{gio, glib};

use super::super::{Item, convert, icon, registry};
use super::bus;
use crate::platform::dbus::{NameWatch, Object, Props};
use crate::platform::guard::Timer;
use crate::platform::io::pool;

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
    /// The read of the properties in flight; the next read, or the item's going, abandons it.
    reading: RefCell<Option<glib::JoinHandle<()>>>,
    refresh: Timer,
    /// Running while the bus name has no owner.
    grace: Timer,
    signals: RefCell<Option<gio::SignalSubscription>>,
    watch: RefCell<Option<NameWatch>>,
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
        let (name, path) = registry::split(id)?;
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
            reading: RefCell::default(),
            refresh: Timer::default(),
            grace: Timer::default(),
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
        bus::call(&self.connection, self.at(), method, Some(args)).await.map(drop)
    }

    /// Calls one of the item's own methods; `Ok(false)` when it hasn't that method.
    pub async fn call_if_known(&self, method: &str, args: glib::Variant) -> Result<bool, String> {
        bus::call_if_known(&self.connection, self.at(), method, Some(args)).await
    }

    /// The item's interface, the first name until its properties have been read.
    fn at(&self) -> Object<'_> {
        let iface = self.iface.get().unwrap_or(bus::ITEM_IFACES[0]);
        Object { name: &self.name, path: &self.path, iface }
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
        let weak = self.weak.clone();
        let watch = NameWatch::new(&self.connection, &self.name, move |owner| {
            let Some(p) = weak.upgrade() else { return };
            match owner {
                Some(owner) => p.owner_appeared(owner),
                None => p.owner_vanished(),
            }
        });
        self.watch.replace(Some(watch));
    }

    fn owner_appeared(&self, owner: &str) {
        self.grace.stop();
        self.owner.replace(Some(owner.to_owned()));
        (self.hooks.changed)();
    }

    fn owner_vanished(&self) {
        if self.grace.is_pending() {
            return;
        }
        let weak = self.weak.clone();
        self.grace.once(GRACE, move || {
            if let Some(p) = weak.upgrade() {
                (p.hooks.gone)(&p.id);
            }
        });
    }

    fn changed(&self) {
        if self.refresh.is_pending() {
            return;
        }
        let weak = self.weak.clone();
        self.refresh.once(SETTLE, move || {
            if let Some(p) = weak.upgrade() {
                p.read();
            }
        });
    }

    /// Reads the properties again.
    pub fn read(&self) {
        let weak = self.weak.clone();
        let (connection, name, path) =
            (self.connection.clone(), self.name.clone(), self.path.clone());
        let known = self.iface.get();
        let task = glib::spawn_future_local(async move {
            let read = bus::item_properties(&connection, &name, &path, known).await;
            match read {
                Ok((iface, props)) => Self::got(&weak, iface, props).await,
                // Electron hides its object and keeps its bus name: an item with nothing left to
                // read is gone. A timeout may pass, so it isn't.
                Err(e) if e.timed_out => {
                    let Some(p) = weak.upgrade() else { return };
                    log::debug!(target: "tray", "{} didn't answer: {}", p.id, e.message)
                }
                Err(e) => {
                    let Some(p) = weak.upgrade() else { return };
                    log::debug!(target: "tray", "dropped the item {}: {}", p.id, e.message);
                    (p.hooks.gone)(&p.id);
                }
            }
        });
        self.reading.replace(Some(task)).iter().for_each(|old| old.abort());
    }

    // Takes the properties, then resolves the icon off the main thread. The item isn't held while
    // that waits: the read is the item's own task.
    async fn got(weak: &Weak<Self>, iface: &'static str, props: Props) {
        let Some(job) = weak.upgrade().map(|p| p.resolving(iface, &props)) else { return };
        let icon = job.await;
        let Some(p) = weak.upgrade() else { return };
        let get = |name: &str| props.get(name).cloned();
        p.item.replace(Some(convert::item(&p.id, &get, icon)));
        p.props.replace(props);
        (p.hooks.changed)();
    }

    fn resolving(
        &self,
        iface: &'static str,
        props: &Props,
    ) -> impl Future<Output = Option<String>> + use<> {
        self.iface.set(Some(iface));
        let source = convert::icon_source(&|name: &str| props.get(name).cloned());
        let in_theme = source.name.as_deref().is_some_and(in_theme);
        let folder = self.folder.clone();
        let resolving = pool::run(move || icon::resolve(&source, in_theme, &folder));
        async move { resolving.await.unwrap_or(None) }
    }
}

impl Drop for ItemProxy {
    fn drop(&mut self) {
        self.reading.take().iter().for_each(|task| task.abort());
    }
}

// Whether the icon theme has `name`; never without a display.
fn in_theme(name: &str) -> bool {
    gtk::is_initialized()
        && gtk::gdk::Display::default()
            .is_some_and(|d| gtk::IconTheme::for_display(&d).has_icon(name))
}
