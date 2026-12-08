// Following whether a bus name has an owner, until dropped.
use gtk::gio;

/// Calls its function with whether the name has an owner: once when known, then on each change.
pub struct NameWatch(Option<gio::WatcherId>);

impl NameWatch {
    pub fn new(connection: &gio::DBusConnection, name: &str, f: impl Fn(bool) + 'static) -> Self {
        let f = std::rc::Rc::new(f);
        let on_vanished = f.clone();
        let id = gio::bus_watch_name_on_connection(
            connection,
            name,
            gio::BusNameWatcherFlags::NONE,
            move |_, _, _| f(true),
            move |_, _| on_vanished(false),
        );
        Self(Some(id))
    }
}

impl Drop for NameWatch {
    fn drop(&mut self) {
        if let Some(id) = self.0.take() {
            gio::bus_unwatch_name(id);
        }
    }
}
