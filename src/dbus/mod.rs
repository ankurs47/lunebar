// D-Bus for the built-in services and `bar.dbus` (architecture.md, "Dependencies"): gio's proxies,
// async on the main loop, with cached properties and signals. A proxy never starts a daemon that isn't running
// (a bar mustn't spawn daemons); it follows the name's owner, refetching the properties when one
// appears and clearing them when it goes.
use gtk::gio::prelude::*;
use gtk::{gio, glib};

mod bus;
mod buses;
mod call;
pub mod introspection;
mod name_owner;
mod name_watch;
pub(crate) mod notifier;
mod properties;

pub use bus::Bus;
pub use buses::{Buses, UnknownBus};
pub use call::{call, call_interactive};
pub use name_owner::NameOwner;
pub use name_watch::NameWatch;
pub use properties::Properties;

/// How long a call waits for its answer, as gio takes it.
pub const TIMEOUT_MS: i32 = 5000;
/// How long anything on a bus is waited for: connecting, making a proxy, a call.
pub const TIMEOUT: std::time::Duration =
    std::time::Duration::from_millis(TIMEOUT_MS.unsigned_abs() as u64);

/// The interface every object has for reading and writing its properties.
pub const PROPERTIES: &str = "org.freedesktop.DBus.Properties";

/// Whether `path` is a valid D-Bus object path; proxies and calls assert on one that isn't.
pub fn is_object_path(path: &str) -> bool {
    glib::Variant::is_object_path(path)
}

/// Properties by name, as `GetAll` and `a{sv}` arguments carry them.
pub type Props = std::collections::HashMap<String, glib::Variant>;

/// One interface of an object a name owns: where a proxy points and a call goes.
#[derive(Clone, Copy, Debug)]
pub struct Object<'a> {
    pub name: &'a str,
    pub path: &'a str,
    pub iface: &'a str,
}

/// A proxy for `at` on `bus` that has fetched its properties, made within 5 s for the connection
/// and 5 s for the proxy, and until `cancel`. It never starts the daemon (a name without an owner
/// gives a proxy with no properties) and its calls time out after 5 s.
pub fn proxy(
    bus: &Bus,
    at: Object<'_>,
    cancel: &gio::Cancellable,
) -> impl Future<Output = Result<gio::DBusProxy, glib::Error>> + use<> {
    let (connecting, cancel) = (bus.connect_until(cancel), cancel.clone());
    let (name, path, iface) = (at.name.to_owned(), at.path.to_owned(), at.iface.to_owned());
    async move {
        let connection = connecting.await?;
        let flags = gio::DBusProxyFlags::DO_NOT_AUTO_START;
        let making =
            gio::DBusProxy::new_future(&connection, flags, None, Some(&name), &path, &iface);
        let timed_out = || format!("no answer from {name}");
        let made = crate::io::within(TIMEOUT, &cancel, making, timed_out).await;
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

/// For an ObjectManager client, the types GLib uses when given no function: an object proxy, and a
/// plain proxy per interface. Passed explicitly, as gio-rs 0.22 leaks a box when given none (no
/// destroy notify).
pub fn proxy_type(_: &gio::DBusObjectManagerClient, _: &str, iface: Option<&str>) -> glib::Type {
    match iface {
        Some(_) => gio::DBusProxy::static_type(),
        None => gio::DBusObjectProxy::static_type(),
    }
}

/// `f()` after the cached properties change: on a `PropertiesChanged`, and when the owner comes
/// (gio notifies `g-name-owner` once it has fetched the new owner's properties) or goes, which
/// gio doesn't always report as a property change. The handlers, for `guard::Handlers`.
pub fn on_properties_changed(
    proxy: &gio::DBusProxy,
    f: impl Fn() + 'static,
) -> Vec<glib::SignalHandlerId> {
    let f = std::rc::Rc::new(f);
    let on_owner = f.clone();
    let changed = proxy.connect_local("g-properties-changed", false, move |_| {
        f();
        None
    });
    vec![changed, proxy.connect_notify_local(Some("g-name-owner"), move |_, _| on_owner())]
}

/// `f(owned)` when the name gains or loses its owner. The handler, for `guard::Handlers`.
pub fn on_owner_changed(
    proxy: &gio::DBusProxy,
    f: impl Fn(bool) + 'static,
) -> glib::SignalHandlerId {
    proxy.connect_notify_local(Some("g-name-owner"), move |proxy, _| {
        f(proxy.name_owner().is_some());
    })
}

/// `f(signal, parameters)` for each signal the object emits on the proxy's interface.
pub fn on_signal(
    proxy: &gio::DBusProxy,
    f: impl Fn(&str, &glib::Variant) + 'static,
) -> glib::SignalHandlerId {
    proxy.connect_local("g-signal", false, move |args| {
        let signal = args.get(2).and_then(|v| v.get::<String>().ok());
        let parameters = args.get(3).and_then(|v| v.get::<glib::Variant>().ok());
        if let (Some(signal), Some(parameters)) = (signal, parameters) {
            f(&signal, &parameters);
        }
        None
    })
}

/// All the proxy's cached properties, unboxed.
pub fn cached_all(proxy: &gio::DBusProxy) -> Props {
    let names = proxy.cached_property_names();
    names.iter().filter_map(|name| Some((name.to_string(), cached(proxy, name)?))).collect()
}

/// A cached property as `T`; `None` when it isn't cached (no owner) or has another type.
pub fn property<T: glib::variant::FromVariant>(proxy: &gio::DBusProxy, name: &str) -> Option<T> {
    cached(proxy, name)?.get()
}

/// A cached property, unboxed: some daemons declare a property as a variant and send the value
/// inside one more (tuned-ppd's `ActiveProfile` is `<<'balanced'>>`).
pub fn cached(proxy: &gio::DBusProxy, name: &str) -> Option<glib::Variant> {
    proxy.cached_property(name).map(unboxed)
}

/// Sets `property` of the proxy's interface to `value`, which has the property's own type (the
/// call boxes it in the variant `Set` takes).
pub async fn set_property(
    proxy: &gio::DBusProxy,
    property: &str,
    value: glib::Variant,
) -> Result<(), glib::Error> {
    let params = (proxy.interface_name().as_str(), property, value).to_variant();
    let set = format!("{PROPERTIES}.Set");
    let flags = gio::DBusCallFlags::NO_AUTO_START;
    proxy.call_future(&set, Some(&params), flags, TIMEOUT_MS).await.map(drop)
}

/// An error's message without the `GDBus.Error:<name>: ` gio puts in front of a remote one.
pub fn readable(e: &glib::Error) -> String {
    let mut e = e.clone();
    gio::DBusError::strip_remote_error(&mut e);
    e.message().to_owned()
}

/// `value` with any variants around it taken off.
pub fn unboxed(mut value: glib::Variant) -> glib::Variant {
    while value.type_() == glib::VariantTy::VARIANT {
        match value.as_variant() {
            Some(inner) => value = inner,
            None => break,
        }
    }
    value
}

#[cfg(test)]
mod tests {
    use super::*;
    use glib::variant::ToVariant;

    use crate::fakes::bus::{FakeService, NAME, PATH, PrivateBus};
    use crate::testing::{connect, on_main_context};

    const AT: Object<'static> = Object { name: NAME, path: PATH, iface: NAME };

    #[test]
    fn set_property_sends_the_value_once_boxed() {
        on_main_context(|| {
            let context = glib::MainContext::default();
            let _owned = context.acquire().expect("the main context");
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let service = FakeService::start(&connect(&bus)).expect("the service");
            service.own_name(true);
            let flags = gio::DBusProxyFlags::DO_NOT_AUTO_START;
            let making =
                gio::DBusProxy::new_future(&connect(&bus), flags, None, Some(NAME), PATH, NAME);
            let proxy = context.block_on(making).expect("a proxy");
            context.block_on(set_property(&proxy, "Count", 7u32.to_variant())).expect("set");
            let twice = glib::Variant::from_variant(&7u32.to_variant());
            let e = context.block_on(set_property(&proxy, "Count", twice)).expect_err("rejected");
            assert!(readable(&e).contains("Expected type"), "{}", readable(&e));
            assert!(!readable(&e).starts_with("GDBus.Error"));
        });
    }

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

    #[test]
    fn nested_variants_are_unboxed() {
        let boxed = glib::Variant::from_variant(&glib::Variant::from_variant(&"x".to_variant()));
        assert_eq!(unboxed(boxed).get::<String>().as_deref(), Some("x"));
        assert_eq!(unboxed(5u32.to_variant()).get::<u32>(), Some(5));
    }
}
