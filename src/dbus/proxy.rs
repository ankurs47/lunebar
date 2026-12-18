// Making proxies: never starting the daemon, bounded by a timeout and the owner's cancel, and
// with the shared call timeout.
use std::time::Duration;

use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::{Bus, Object, TIMEOUT, TIMEOUT_MS};

/// A proxy for `at` on `bus` that has fetched its properties, made within 5 s for the connection
/// and 5 s for the proxy, and until `cancel`. It never starts the daemon (a name without an owner
/// gives a proxy with no properties) and its calls time out after 5 s.
pub fn proxy(
    bus: &Bus,
    at: Object<'_>,
    cancel: &gio::Cancellable,
) -> impl Future<Output = Result<gio::DBusProxy, glib::Error>> + use<> {
    let (connecting, cancel) = (bus.connect_until(cancel), cancel.clone());
    let at = Target::from(at);
    async move {
        let connection = connecting.await?;
        let flags = gio::DBusProxyFlags::NONE;
        proxy_on(&connection, at.object(), flags, TIMEOUT, &cancel).await
    }
}

/// As `proxy`, on `connection` with `flags` besides never starting the daemon, made within
/// `limit`: for `bar.dbus`, whose objects may take longer to send their properties.
pub fn proxy_on(
    connection: &gio::DBusConnection,
    at: Object<'_>,
    flags: gio::DBusProxyFlags,
    limit: Duration,
    cancel: &gio::Cancellable,
) -> impl Future<Output = Result<gio::DBusProxy, glib::Error>> + use<> {
    let flags = flags | gio::DBusProxyFlags::DO_NOT_AUTO_START;
    let Object { name, path, iface } = at;
    let making = gio::DBusProxy::new_future(connection, flags, None, Some(name), path, iface);
    let (name, cancel) = (name.to_owned(), cancel.clone());
    async move {
        let timed_out = || format!("no answer from {name}");
        let made = crate::io::within(limit, &cancel, making, timed_out).await;
        made.inspect(|proxy| proxy.set_default_timeout(TIMEOUT_MS))
    }
}

/// Makes a proxy for `iface` at `path` of `name` on the system bus, as `proxy` does; `done` gets
/// it, or the error, within 10 s. Not cancellable: its callers move to `ProxySet` and
/// `WatchedProxy` (#369), and it goes.
pub fn system_proxy(
    name: &str,
    path: &str,
    iface: &str,
    done: impl FnOnce(Result<gio::DBusProxy, glib::Error>) + 'static,
) {
    let making = proxy(&Bus::System, Object { name, path, iface }, &gio::Cancellable::new());
    glib::spawn_future_local(async move { done(making.await) });
}

/// An `Object` that outlives the borrow it came from, while the bus connects.
struct Target {
    name: String,
    path: String,
    iface: String,
}

impl From<Object<'_>> for Target {
    fn from(at: Object<'_>) -> Self {
        Self { name: at.name.to_owned(), path: at.path.to_owned(), iface: at.iface.to_owned() }
    }
}

impl Target {
    fn object(&self) -> Object<'_> {
        Object { name: &self.name, path: &self.path, iface: &self.iface }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::dbus::{cached_all, property};
    use crate::fakes::bus::{FakeService, NAME, PATH, PrivateBus};
    use crate::testing::{connect, on_main_context};

    const AT: Object<'static> = Object { name: NAME, path: PATH, iface: NAME };

    #[test]
    fn a_proxy_has_the_properties_and_the_call_timeout() {
        on_main_context(|| {
            let context = glib::MainContext::default();
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let service = FakeService::start(&connect(&bus)).expect("the service");
            service.own_name(true);
            service.set_count(3);
            let making = proxy(&Bus::Given(connect(&bus)), AT, &gio::Cancellable::new());
            let proxy = context.block_on(making).expect("a proxy");
            assert_eq!(property::<u32>(&proxy, "Count"), Some(3));
            assert_eq!(proxy.default_timeout(), TIMEOUT_MS);
            assert!(proxy.flags().contains(gio::DBusProxyFlags::DO_NOT_AUTO_START));
        });
    }

    #[test]
    fn extra_flags_keep_the_daemon_unstarted() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let flags = gio::DBusProxyFlags::GET_INVALIDATED_PROPERTIES;
            let cancel = gio::Cancellable::new();
            let making = proxy_on(&connect(&bus), AT, flags, TIMEOUT, &cancel);
            let proxy = glib::MainContext::default().block_on(making).expect("a proxy");
            assert!(proxy.flags().contains(flags | gio::DBusProxyFlags::DO_NOT_AUTO_START));
        });
    }

    #[test]
    fn a_name_without_an_owner_gives_an_empty_proxy() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let making = proxy(&Bus::Given(connect(&bus)), AT, &gio::Cancellable::new());
            let proxy = glib::MainContext::default().block_on(making).expect("a proxy");
            assert_eq!(proxy.name_owner(), None);
            assert!(cached_all(&proxy).is_empty());
        });
    }

    #[test]
    fn a_cancelled_owner_ends_the_making() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let cancel = gio::Cancellable::new();
            cancel.cancel();
            let making = proxy(&Bus::Given(connect(&bus)), AT, &cancel);
            let result = glib::MainContext::default().block_on(making);
            assert!(result.is_err_and(|e| e.matches(gio::IOErrorEnum::Cancelled)));
        });
    }
}
