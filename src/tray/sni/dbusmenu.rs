// An item's dbusmenu (com.canonical.dbusmenu): its entries, read when a dropdown opens, and clicks
// sent back. Apps fill menus lazily: `AboutToShow` asks them to, and when it says the layout needs
// an update, the read waits for their `LayoutUpdated` (briefly; some never send it). Apps that
// don't implement `AboutToShow` or the `opened` event are read as they are.
use std::cell::RefCell;
use std::path::PathBuf;
use std::rc::Rc;
use std::time::Duration;

use futures_util::future::{self, Either};
use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::bus;
use crate::tray::{MenuEntry, layout};

const IFACE: &str = "com.canonical.dbusmenu";

/// How long a read waits for an app to fill its menu after `AboutToShow`.
const FILL_WAIT: Duration = Duration::from_millis(300);

/// Where a menu lives.
pub struct Menu {
    pub connection: gio::DBusConnection,
    pub name: String,
    pub path: String,
}

impl Menu {
    fn at(&self) -> (&str, &str, &str) {
        (&self.name, &self.path, IFACE)
    }

    /// The entries under `parent`, after letting the app fill them.
    pub async fn entries(&self, parent: i32, folder: PathBuf) -> Result<Vec<MenuEntry>, String> {
        let _ = self.event(parent, "opened").await;
        self.about_to_show(parent).await;
        let args = (parent, -1i32, Vec::<String>::new()).to_variant();
        let reply = bus::call(&self.connection, self.at(), "GetLayout", Some(args)).await?;
        let node = reply.try_child_value(1).ok_or("a malformed layout")?;
        crate::host::pool::run(move || layout::children(&node, &folder))
            .await
            .map_err(|_| "the layout couldn't be read".to_owned())
    }

    /// Tells the app `entry` was clicked.
    pub async fn click(&self, entry: i32) -> Result<(), String> {
        self.event(entry, "clicked").await
    }

    async fn event(&self, entry: i32, event: &str) -> Result<(), String> {
        let data = glib::Variant::from_variant(&0i32.to_variant());
        let args = (entry, event, data, timestamp()).to_variant();
        bus::call(&self.connection, self.at(), "Event", Some(args)).await.map(drop)
    }

    // `AboutToShow`, then `LayoutUpdated` if the app says it'll update; errors are ignored.
    async fn about_to_show(&self, parent: i32) {
        let (updated, wait) = futures_channel::oneshot::channel::<()>();
        let updated = Rc::new(RefCell::new(Some(updated)));
        let _subscription = self.connection.subscribe_to_signal(
            Some(&self.name),
            Some(IFACE),
            Some("LayoutUpdated"),
            Some(&self.path),
            None,
            gio::DBusSignalFlags::NONE,
            move |_| {
                if let Some(sender) = updated.borrow_mut().take() {
                    let _ = sender.send(());
                }
            },
        );
        let reply =
            bus::call(&self.connection, self.at(), "AboutToShow", Some((parent,).to_variant()))
                .await;
        let needs_update = reply.ok().and_then(|r| r.get::<(bool,)>()).is_some_and(|(b,)| b);
        if needs_update {
            let timeout = glib::timeout_future(FILL_WAIT);
            if let Either::Right(_) = future::select(wait, Box::pin(timeout)).await {
                log::debug!(target: "tray", "{} didn't update its menu in time", self.name);
            }
        }
    }
}

// Seconds since the epoch, which some apps want as the event's time.
fn timestamp() -> u32 {
    let now = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH);
    now.map_or(0, |d| u32::try_from(d.as_secs()).unwrap_or(u32::MAX))
}
