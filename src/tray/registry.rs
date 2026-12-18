// What the watcher keeps: the items registered with it, in order, each with the bus name whose
// owner going removes it. Apps register loosely: a bus name (well-known or unique, the path then
// being `/StatusNotifierItem`), a bare object path (Electron, libappindicator: the sender is the
// name), or a name and path run together. The same item registered twice is listed once.

/// Where SNI items live when a registration names only the bus name.
pub const DEFAULT_PATH: &str = "/StatusNotifierItem";

#[derive(Default)]
pub struct Registry {
    /// `(id, bus name)`, in order of registration.
    items: Vec<(String, String)>,
}

/// The bus name and object path a registration means, `None` when it means nothing.
pub fn parse(sender: &str, arg: &str) -> Option<(String, String)> {
    let (name, path) = match arg.find('/') {
        Some(0) => (sender, arg),
        Some(i) => (&arg[..i], &arg[i..]),
        None => (arg, DEFAULT_PATH),
    };
    // Both reach D-Bus calls and proxies, which assert on a malformed name or path.
    let valid = gtk::gio::dbus_is_name(name)
        && path.len() > 1
        && glib::variant::ObjectPath::try_from(path.to_owned()).is_ok();
    valid.then(|| (name.to_owned(), path.to_owned()))
}

/// An item's id: its bus name and path, as the watcher lists it.
pub fn id(name: &str, path: &str) -> String {
    format!("{name}{path}")
}

/// The bus name and path in an id the watcher listed.
pub fn split(id: &str) -> Option<(String, String)> {
    if id.starts_with('/') || !id.contains('/') {
        return None;
    }
    parse("", id)
}

impl Registry {
    /// Adds the item; `false` when it was listed already.
    pub fn add(&mut self, id: String, name: String) -> bool {
        if self.items.iter().any(|(i, _)| *i == id) {
            return false;
        }
        self.items.push((id, name));
        true
    }

    /// Removes the items of bus name `name`; their ids.
    pub fn remove_name(&mut self, name: &str) -> Vec<String> {
        let (gone, kept) =
            std::mem::take(&mut self.items).into_iter().partition(|(_, n)| n == name);
        self.items = kept;
        gone.into_iter().map(|(id, _)| id).collect::<Vec<_>>()
    }

    pub fn ids(&self) -> Vec<String> {
        self.items.iter().map(|(id, _)| id.clone()).collect()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn registrations_name_a_bus_name_and_a_path() {
        let parsed = |arg| parse(":1.7", arg);
        assert_eq!(
            parsed("/org/ayatana/NotificationItem/x"),
            Some((":1.7".into(), "/org/ayatana/NotificationItem/x".into()))
        );
        assert_eq!(
            parsed("org.kde.StatusNotifierItem-5-1"),
            Some(("org.kde.StatusNotifierItem-5-1".into(), DEFAULT_PATH.into()))
        );
        assert_eq!(parsed(":1.9/Item"), Some((":1.9".into(), "/Item".into())));
        assert_eq!(parsed(""), None);
        assert_eq!(parsed("/"), None);
    }

    #[test]
    fn malformed_names_and_paths_mean_nothing() {
        let parsed = |arg| parse(":1.7", arg);
        assert_eq!(parsed("not a name"), None);
        assert_eq!(parsed("org.x/bad//path"), None);
        assert_eq!(parsed("org.x/trailing/"), None);
        assert_eq!(parsed("/bad path"), None);
        assert_eq!(parsed("1bad/x"), None);
    }

    #[test]
    fn ids_split_back() {
        assert_eq!(
            split(&id(":1.7", "/StatusNotifierItem")),
            Some((":1.7".into(), DEFAULT_PATH.into()))
        );
        assert_eq!(split("/no/name"), None);
        assert_eq!(split("noname"), None);
    }

    #[test]
    fn items_are_listed_once_and_go_with_their_name() {
        let mut registry = Registry::default();
        assert!(registry.add("a/x".into(), "a".into()));
        assert!(!registry.add("a/x".into(), "a".into()));
        assert!(registry.add("b/x".into(), "b".into()));
        assert!(registry.add("a/y".into(), "a".into()));
        assert_eq!(registry.remove_name("a"), ["a/x", "a/y"]);
        assert_eq!(registry.ids(), ["b/x"]);
    }
}
