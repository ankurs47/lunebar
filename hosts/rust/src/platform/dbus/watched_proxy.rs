// A proxy that owns its handlers: dropping it disconnects them, so no callback runs after its
// owner has let it go and nothing needs a generation counter to ignore late ones.
use gtk::{gio, glib};

use super::{Bus, Object};
use crate::platform::guard::Handlers;

pub struct WatchedProxy {
    handlers: Handlers<gio::DBusProxy>,
}

impl WatchedProxy {
    pub fn new(proxy: gio::DBusProxy) -> Self {
        Self { handlers: Handlers::new(&proxy, Vec::new()) }
    }

    /// Makes the proxy as `dbus::proxy` does, with no handlers yet.
    pub fn open(
        bus: &Bus,
        at: Object<'_>,
        cancel: &gio::Cancellable,
    ) -> impl Future<Output = Result<Self, glib::Error>> + use<> {
        let making = super::proxy(bus, at, cancel);
        async move { making.await.map(Self::new) }
    }

    pub fn proxy(&self) -> &gio::DBusProxy {
        self.handlers.object()
    }

    /// Also `f()` after the cached properties change, as `dbus::on_properties_changed` says.
    pub fn on_properties_changed(mut self, f: impl Fn() + 'static) -> Self {
        let ids = super::on_properties_changed(self.proxy(), f);
        self.handlers.add(ids);
        self
    }

    /// Also `f(changed)` after the cached properties change, given the `a{sv}` that changed.
    pub fn on_properties_changed_with(mut self, f: impl Fn(&glib::Variant) + 'static) -> Self {
        let ids = super::on_properties_changed_with(self.proxy(), f);
        self.handlers.add(ids);
        self
    }

    /// Also `f(owned)` when the name gains or loses its owner.
    pub fn on_owner_changed(mut self, f: impl Fn(bool) + 'static) -> Self {
        let id = super::on_owner_changed(self.proxy(), f);
        self.handlers.add([id]);
        self
    }

    /// Also `f(signal, parameters)` for each signal of the proxy's interface.
    pub fn on_signal(mut self, f: impl Fn(&str, &glib::Variant) + 'static) -> Self {
        let id = super::on_signal(self.proxy(), f);
        self.handlers.add([id]);
        self
    }
}

#[cfg(test)]
mod tests {
    use std::cell::{Cell, RefCell};
    use std::rc::Rc;

    use gtk::gio::prelude::*;
    use gtk::glib::variant::ToVariant;

    use super::*;
    use crate::fakes::bus::{FakeService, NAME, PATH, PrivateBus};
    use crate::testing::{connect, on_main_context, run_until};

    const AT: Object<'static> = Object { name: NAME, path: PATH, iface: NAME };

    #[test]
    fn calls_back_until_dropped_and_lets_the_proxy_go() {
        on_main_context(|| {
            let context = glib::MainContext::default();
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let service = FakeService::start(&connect(&bus)).expect("the service");
            service.own_name(true);
            let seen = Rc::new(RefCell::new(Vec::new()));
            let client = Bus::Given(connect(&bus));
            let open =
                || context.block_on(WatchedProxy::open(&client, AT, &gio::Cancellable::new()));
            let watched = watch(open().expect("a proxy"), &seen);
            // On the same connection, so it hears each owner change when the watched one would.
            let witnessed = Rc::new(Cell::new(0));
            let count = witnessed.clone();
            let _witness = open()
                .expect("a second proxy")
                .on_owner_changed(move |_| count.set(count.get() + 1));
            service.set_count(1);
            let ping = ("hi",).to_variant();
            let emitting =
                watched.proxy().call_future("Emit", Some(&ping), gio::DBusCallFlags::NONE, -1);
            context.block_on(emitting).expect("emitted");
            service.own_name(false);
            let expected = ["properties", "signal Ping", "owner false"];
            assert!(run_until(|| expected.iter().all(|e| seen.borrow().contains(&e.to_string()))));

            let proxy = watched.proxy().downgrade();
            drop(watched);
            let (calls, owner_changes) = (seen.borrow().len(), witnessed.get());
            service.own_name(true);
            assert!(run_until(|| witnessed.get() > owner_changes), "the new owner was announced");
            assert_eq!(seen.borrow().len(), calls, "nothing after the drop");
            assert!(proxy.upgrade().is_none(), "the proxy is freed");
        });
    }

    fn watch(watched: WatchedProxy, seen: &Rc<RefCell<Vec<String>>>) -> WatchedProxy {
        let (properties, owner, signals) = (seen.clone(), seen.clone(), seen.clone());
        watched
            .on_properties_changed(move || properties.borrow_mut().push("properties".into()))
            .on_owner_changed(move |owned| owner.borrow_mut().push(format!("owner {owned}")))
            .on_signal(move |name, _| signals.borrow_mut().push(format!("signal {name}")))
    }
}
