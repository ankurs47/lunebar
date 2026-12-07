// The tray (services.md, `svc.tray`): the StatusNotifierItems apps show, and their dbusmenus, read
// and driven through a backend. The real one hosts them over the session bus (and runs the watcher
// when nobody else does); the fake is for `lunebar --test`.
mod convert;
pub mod fake;
mod icon;
mod layout;
mod registry;
mod sni;
mod watcher;

use std::rc::Rc;

use futures_util::future::LocalBoxFuture;

pub use sni::Sni;

/// One StatusNotifierItem.
#[derive(Clone, Debug, PartialEq)]
pub struct Item {
    /// Its bus name and object path, `":1.42/StatusNotifierItem"`.
    pub id: String,
    /// SNI's `Id`, the app's own name for the item (`steam`, `nm-applet`).
    pub sni_id: Option<String>,
    /// Its title, else its SNI id.
    pub title: Option<String>,
    /// A theme icon name, or the path of a file (pixmaps are written out as PNG files).
    pub icon: Option<String>,
    /// `"active"`, `"passive"` or `"attention"`.
    pub status: &'static str,
    /// Plain text: the tooltip's title, then its description.
    pub tooltip: Option<String>,
    pub has_menu: bool,
    /// SNI `ItemIsMenu`: a click opens the menu.
    pub menu_only: bool,
}

/// What the backend knows. `available` is the bar being registered as a host.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Snapshot {
    pub available: bool,
    /// In order of registration.
    pub items: Vec<Item>,
}

/// One dbusmenu entry; invisible entries are left out.
#[derive(Clone, Debug, PartialEq)]
pub struct MenuEntry {
    pub id: i32,
    /// Without mnemonic underscores.
    pub label: String,
    /// As an item's: a theme name or a file.
    pub icon: Option<String>,
    pub enabled: bool,
    pub separator: bool,
    /// `"check"` or `"radio"`.
    pub toggle: Option<&'static str>,
    pub checked: bool,
    /// It opens a submenu, whose entries may only come when it is opened.
    pub submenu: bool,
    pub children: Vec<MenuEntry>,
}

impl Default for MenuEntry {
    fn default() -> Self {
        Self {
            id: 0,
            label: String::new(),
            icon: None,
            enabled: true,
            separator: false,
            toggle: None,
            checked: false,
            submenu: false,
            children: Vec::new(),
        }
    }
}

#[derive(Clone, Debug, PartialEq)]
pub enum Request {
    /// The item's primary action; fails when the item has none.
    Activate(String),
    SecondaryActivate(String),
    /// Steps, positive down or right; `vertical` or not.
    Scroll {
        item: String,
        delta: i32,
        vertical: bool,
    },
    /// The menu entry `entry` of `item` was clicked.
    ClickMenu {
        item: String,
        entry: i32,
    },
}

/// How a request ended: `Err` carries a reason a person can read.
pub type Outcome = LocalBoxFuture<'static, Result<(), String>>;

/// The entries of a menu, or why there are none.
pub type MenuOutcome = LocalBoxFuture<'static, Result<Vec<MenuEntry>, String>>;

pub trait Backend {
    /// Called after each change to the snapshot.
    fn listen(&self, on_change: Rc<dyn Fn()>);

    fn snapshot(&self) -> Snapshot;

    fn send(&self, request: Request) -> Outcome;

    /// The entries under `parent` (0 for the whole menu) of `item`'s menu, after telling the app
    /// it's about to be shown.
    fn menu(&self, item: &str, parent: i32) -> MenuOutcome;
}
