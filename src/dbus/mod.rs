// D-Bus for the built-in services and `bar.dbus` (architecture.md, "Dependencies"): gio's proxies,
// async on the main loop, with cached properties and signals. A proxy never starts a daemon that isn't running
// (a bar mustn't spawn daemons); it follows the name's owner, refetching the properties when one
// appears and clearing them when it goes.
use gtk::gio::prelude::*;
use gtk::{gio, glib};

pub mod introspection;
mod name_owner;
mod name_watch;

pub use name_owner::NameOwner;
pub use name_watch::NameWatch;

/// How long a call waits for its answer.
pub const TIMEOUT_MS: i32 = 5000;

/// Makes a proxy for `iface` at `path` of `name` on the system bus; `done` gets it, or the error
/// when there is no bus.
pub fn system_proxy(
    name: &str,
    path: &str,
    iface: &str,
    done: impl FnOnce(Result<gio::DBusProxy, glib::Error>) + 'static,
) {
    gio::DBusProxy::for_bus(
        gio::BusType::System,
        gio::DBusProxyFlags::DO_NOT_AUTO_START,
        None,
        name,
        path,
        iface,
        gio::Cancellable::NONE,
        move |result| {
            if let Ok(proxy) = &result {
                proxy.set_default_timeout(TIMEOUT_MS);
            }
            done(result);
        },
    );
}

/// `f()` after the cached properties change: on a `PropertiesChanged`, and when the owner comes
/// (gio notifies `g-name-owner` once it has fetched the new owner's properties) or goes, which
/// gio doesn't always report as a property change.
pub fn on_properties_changed(proxy: &gio::DBusProxy, f: impl Fn() + 'static) {
    let f = std::rc::Rc::new(f);
    let on_owner = f.clone();
    proxy.connect_local("g-properties-changed", false, move |_| {
        f();
        None
    });
    proxy.connect_notify_local(Some("g-name-owner"), move |_, _| on_owner());
}

/// `f(owned)` when the name gains or loses its owner.
pub fn on_owner_changed(proxy: &gio::DBusProxy, f: impl Fn(bool) + 'static) {
    proxy.connect_notify_local(Some("g-name-owner"), move |proxy, _| {
        f(proxy.name_owner().is_some());
    });
}

/// `f(signal, parameters)` for each signal the object emits on the proxy's interface.
pub fn on_signal(proxy: &gio::DBusProxy, f: impl Fn(&str, &glib::Variant) + 'static) {
    proxy.connect_local("g-signal", false, move |args| {
        let signal = args.get(2).and_then(|v| v.get::<String>().ok());
        let parameters = args.get(3).and_then(|v| v.get::<glib::Variant>().ok());
        if let (Some(signal), Some(parameters)) = (signal, parameters) {
            f(&signal, &parameters);
        }
        None
    });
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

    #[test]
    fn nested_variants_are_unboxed() {
        let boxed = glib::Variant::from_variant(&glib::Variant::from_variant(&"x".to_variant()));
        assert_eq!(unboxed(boxed).get::<String>().as_deref(), Some("x"));
        assert_eq!(unboxed(5u32.to_variant()).get::<u32>(), Some(5));
    }
}
