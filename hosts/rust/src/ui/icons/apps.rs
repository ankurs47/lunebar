// Installed apps by `app_id` (icons.md, "Resolving"; api.md `bar.apps.lookup`): the desktop entries
// GIO knows, across every XDG_DATA_DIRS (Flatpak's exports included), read on the pool at first use
// and again after GIO reports a change. One index per process, shared by runtimes.
use std::cell::{Cell, RefCell};
use std::rc::Rc;

use futures_channel::oneshot;
use gio_unix::DesktopAppInfo;
use gio_unix::prelude::*;
use gtk::gio;
use gtk::glib;

use crate::platform::guard::Handlers;
use crate::platform::io::pool;

/// What Lunebar uses of a desktop entry, as plain data.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct AppEntry {
    /// The desktop id without `.desktop`: `org.mozilla.firefox`.
    pub id: String,
    pub name: String,
    /// A theme icon name or an absolute path.
    pub icon: Option<String>,
    pub wm_class: Option<String>,
    /// Desktop actions as `(id, name)`.
    pub actions: Vec<(String, String)>,
}

/// The entry for `app_id`, first found of: the exact desktop id, the id in any case,
/// `StartupWMClass`, and the last dotted part of each (`org.wezfurlong.wezterm` ↔ `wezterm`).
pub fn find<'a>(entries: &'a [AppEntry], app_id: &str) -> Option<&'a AppEntry> {
    if app_id.is_empty() {
        return None;
    }
    let same = |a: &str, b: &str| a.eq_ignore_ascii_case(b);
    let wanted_tail = tail(app_id);
    entries
        .iter()
        .find(|e| e.id == app_id)
        .or_else(|| entries.iter().find(|e| same(&e.id, app_id)))
        .or_else(|| entries.iter().find(|e| e.wm_class.as_deref().is_some_and(|c| same(c, app_id))))
        .or_else(|| entries.iter().find(|e| same(tail(&e.id), wanted_tail)))
}

/// The last dotted part of `id`.
fn tail(id: &str) -> &str {
    id.rsplit('.').next().unwrap_or(id)
}

enum State {
    Unread,
    Reading(Vec<oneshot::Sender<()>>),
    Read(Rc<Vec<AppEntry>>),
}

pub struct Apps {
    state: RefCell<State>,
    /// GIO reported a change while the apps were being read: the read is stale.
    dirty: Cell<bool>,
    monitor: RefCell<Option<Handlers<gio::AppInfoMonitor>>>,
}

impl Apps {
    pub fn new() -> Rc<Self> {
        Rc::new(Self {
            state: RefCell::new(State::Unread),
            dirty: Cell::new(false),
            monitor: RefCell::default(),
        })
    }

    /// `entries` in place of the installed apps, for `lunebar --test`.
    pub fn fake(&self, entries: Vec<AppEntry>) {
        *self.state.borrow_mut() = State::Read(Rc::new(entries));
    }

    /// The entry for `app_id`, reading the apps first if they haven't been.
    pub async fn lookup(self: &Rc<Self>, app_id: &str) -> Option<AppEntry> {
        loop {
            if let Some(found) = self.lookup_now(app_id) {
                return found;
            }
            let (sender, receiver) = oneshot::channel();
            match &mut *self.state.borrow_mut() {
                State::Reading(waiting) => waiting.push(sender),
                _ => continue,
            }
            let _ = receiver.await;
        }
    }

    /// The entry for `app_id` if the apps have been read (`Some(None)`: no such app); else starts
    /// reading them and returns `None`.
    pub fn lookup_now(self: &Rc<Self>, app_id: &str) -> Option<Option<AppEntry>> {
        let entries = match &*self.state.borrow() {
            State::Read(entries) => Some(entries.clone()),
            State::Reading(_) => return None,
            State::Unread => None,
        };
        let Some(entries) = entries else {
            self.state.replace(State::Reading(Vec::new()));
            self.read();
            return None;
        };
        Some(find(&entries, app_id).cloned())
    }

    // Reads the installed apps on the pool, apart from any caller, so a caller that goes doesn't
    // leave the read unfinished; then wakes the callers waiting on it.
    fn read(self: &Rc<Self>) {
        self.follow_changes();
        let weak = Rc::downgrade(self);
        glib::spawn_future_local(async move {
            let entries = pool::run(installed).await.unwrap_or_default();
            let Some(apps) = weak.upgrade() else { return };
            // A change during the read made it stale: read again before anyone is told.
            if apps.dirty.replace(false) {
                apps.read();
                return;
            }
            if let State::Reading(waiting) = apps.state.replace(State::Read(Rc::new(entries))) {
                for waiter in waiting {
                    let _ = waiter.send(());
                }
            }
        });
    }

    // After GIO sees desktop files change, the next lookup reads them again; a change during a
    // read has the read start over.
    fn follow_changes(self: &Rc<Self>) {
        if self.monitor.borrow().is_some() {
            return;
        }
        let monitor = gio::AppInfoMonitor::get();
        let weak = Rc::downgrade(self);
        let id = monitor.connect_changed(move |_| {
            if let Some(apps) = weak.upgrade() {
                apps.mark_stale();
            }
        });
        *self.monitor.borrow_mut() = Some(Handlers::new(&monitor, vec![id]));
    }

    fn mark_stale(&self) {
        let mut state = self.state.borrow_mut();
        match &*state {
            State::Read(_) => *state = State::Unread,
            State::Reading(_) => self.dirty.set(true),
            State::Unread => {}
        }
    }
}

// Runs on the pool: the entries GIO knows, hidden ones left out by GIO itself.
fn installed() -> Vec<AppEntry> {
    gio::AppInfo::all()
        .into_iter()
        .filter_map(|info| info.downcast::<DesktopAppInfo>().ok())
        .filter_map(|info| entry(&info))
        .collect()
}

fn entry(info: &DesktopAppInfo) -> Option<AppEntry> {
    let id = info.id()?;
    let actions: Vec<_> = info
        .list_actions()
        .iter()
        .map(|a| (a.to_string(), info.action_name(a).to_string()))
        .collect();
    Some(AppEntry {
        id: id.strip_suffix(".desktop").unwrap_or(&id).to_owned(),
        name: info.name().to_string(),
        // The key itself: GIcon's serialization of a themed icon isn't a plain name.
        icon: info.string("Icon").map(|s| s.to_string()).filter(|s| !s.is_empty()),
        wm_class: info.startup_wm_class().map(|c| c.to_string()),
        actions,
    })
}

/// Starts the app `id`, or its desktop action `action`.
pub fn launch(
    id: &str,
    action: Option<&str>,
    context: &gio::AppLaunchContext,
) -> Result<(), String> {
    let info =
        DesktopAppInfo::new(&format!("{id}.desktop")).ok_or_else(|| format!("no app '{id}'"))?;
    match action {
        // GIO only warns about an unknown action.
        Some(action) if !info.list_actions().iter().any(|a| a == action) => {
            Err(format!("{id} has no action '{action}'"))
        }
        Some(action) => {
            info.launch_action(action, Some(context));
            Ok(())
        }
        None => info.launch(&[], Some(context)).map_err(|e| e.to_string()),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn app(id: &str, wm_class: Option<&str>) -> AppEntry {
        AppEntry { id: id.into(), wm_class: wm_class.map(Into::into), ..AppEntry::default() }
    }

    #[test]
    fn matches_in_order_of_confidence() {
        let entries = [
            app("org.gnome.Nautilus", None),
            app("firefox", None),
            app("code", Some("Code")),
            app("org.wezfurlong.wezterm", None),
            app("Firefox", None),
        ];
        let id = |app_id| find(&entries, app_id).map(|e| e.id.as_str());
        assert_eq!(id("Firefox"), Some("Firefox"));
        assert_eq!(id("FIREFOX"), Some("firefox"));
        assert_eq!(id("code-oss"), None);
        assert_eq!(id("Code"), Some("code"));
        assert_eq!(id("nautilus"), Some("org.gnome.Nautilus"));
        assert_eq!(id("wezterm"), Some("org.wezfurlong.wezterm"));
        assert_eq!(id("org.mozilla.firefox"), Some("firefox"));
        assert_eq!(id(""), None);
    }

    #[test]
    fn a_faked_index_answers_at_once() {
        let apps = Apps::new();
        apps.fake(vec![app("firefox", None)]);
        assert_eq!(apps.lookup_now("firefox").flatten().map(|e| e.id), Some("firefox".into()));
        assert_eq!(apps.lookup_now("nope"), Some(None));
    }

    #[test]
    fn a_change_marks_the_index_stale_or_a_read_in_flight_dirty() {
        let apps = Apps::new();
        apps.fake(vec![app("firefox", None)]);
        apps.mark_stale();
        assert!(matches!(*apps.state.borrow(), State::Unread));
        apps.state.replace(State::Reading(Vec::new()));
        apps.mark_stale();
        assert!(apps.dirty.get(), "a change during a read isn't lost");
        assert!(matches!(*apps.state.borrow(), State::Reading(_)));
    }

    #[test]
    fn letting_go_of_the_monitor_disconnects_the_handler() {
        crate::testing::on_main_context(|| {
            let apps = Apps::new();
            apps.follow_changes();
            // The handler's closure holds the only weak reference, so it's alive while connected.
            assert_eq!(Rc::weak_count(&apps), 1, "connected");
            apps.monitor.take();
            assert_eq!(Rc::weak_count(&apps), 0, "the handler is disconnected and freed");
        });
    }

    #[test]
    fn a_change_during_a_read_has_it_start_over_and_still_answers() {
        crate::testing::on_main_context(|| {
            let apps = Apps::new();
            let answer = Rc::new(RefCell::new(None));
            let (reader, slot) = (apps.clone(), answer.clone());
            glib::spawn_future_local(async move {
                *slot.borrow_mut() = Some(reader.lookup("lunebar-test-no-such-app").await);
            });
            crate::testing::turn();
            assert!(matches!(*apps.state.borrow(), State::Reading(_)), "a read is in flight");
            apps.mark_stale();
            assert!(apps.dirty.get());
            assert!(
                crate::testing::run_until(|| answer.borrow().is_some()),
                "the waiter is answered"
            );
            assert!(!apps.dirty.get(), "the restart took the flag");
            assert!(matches!(*apps.state.borrow(), State::Read(_)));
        });
    }

    #[test]
    fn the_first_lookup_reads_the_installed_apps_once() {
        crate::testing::on_main_context(|| {
            let apps = Apps::new();
            assert_eq!(apps.lookup_now("nope"), None);
            assert_eq!(apps.lookup_now("nope"), None);
            let read = || matches!(*apps.state.borrow(), State::Read(_));
            assert!(crate::testing::run_until(read));
            assert_eq!(apps.lookup_now("lunebar-test-no-such-app"), Some(None));
        });
    }
}
