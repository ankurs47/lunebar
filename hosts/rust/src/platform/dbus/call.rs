// Method calls without a proxy: never starting the daemon, and answered within the call timeout.
use gtk::gio::prelude::*;
use gtk::{gio, glib};

use super::{Object, TIMEOUT_MS};

/// Calls `method` of `at` with `args`; its reply.
pub async fn call(
    connection: &gio::DBusConnection,
    at: Object<'_>,
    method: &str,
    args: Option<&glib::Variant>,
) -> Result<glib::Variant, glib::Error> {
    call_with(connection, at, method, args, gio::DBusCallFlags::NO_AUTO_START).await
}

/// As `call`, but the daemon is started if it isn't running: only for the one service the bar may
/// start (GeoClue).
pub async fn call_starting(
    connection: &gio::DBusConnection,
    at: Object<'_>,
    method: &str,
    args: Option<&glib::Variant>,
) -> Result<glib::Variant, glib::Error> {
    call_with(connection, at, method, args, gio::DBusCallFlags::NONE).await
}

/// As `call`, to the object `proxy` stands for: for the objects a `ProxySet` follows, whose paths
/// aren't known to the caller.
pub async fn call_on(
    proxy: &gio::DBusProxy,
    method: &str,
    args: Option<&glib::Variant>,
) -> Result<glib::Variant, glib::Error> {
    let Some(name) = proxy.name() else {
        return Err(glib::Error::new(gio::IOErrorEnum::InvalidArgument, "the proxy has no name"));
    };
    let (path, iface) = (proxy.object_path(), proxy.interface_name());
    let at = Object { name: &name, path: &path, iface: &iface };
    call(&proxy.connection(), at, method, args).await
}

/// As `call`, letting the daemon ask polkit for the user's consent first (logind's `Reboot`).
pub async fn call_interactive(
    connection: &gio::DBusConnection,
    at: Object<'_>,
    method: &str,
    args: Option<&glib::Variant>,
) -> Result<glib::Variant, glib::Error> {
    let flags =
        gio::DBusCallFlags::NO_AUTO_START | gio::DBusCallFlags::ALLOW_INTERACTIVE_AUTHORIZATION;
    call_with(connection, at, method, args, flags).await
}

async fn call_with(
    connection: &gio::DBusConnection,
    at: Object<'_>,
    method: &str,
    args: Option<&glib::Variant>,
    flags: gio::DBusCallFlags,
) -> Result<glib::Variant, glib::Error> {
    let Object { name, path, iface } = at;
    connection.call_future(Some(name), path, iface, method, args, None, flags, TIMEOUT_MS).await
}

#[cfg(test)]
mod tests {
    use gtk::glib::variant::ToVariant;

    use super::*;
    use crate::fakes::bus::{FakeService, NAME, PATH, PrivateBus};
    use crate::platform::dbus::{Bus, readable};
    use crate::testing::{connect, on_main_context};

    const AT: Object<'static> = Object { name: NAME, path: PATH, iface: NAME };

    #[test]
    fn a_call_answers_with_the_reply_or_the_remote_error() {
        on_main_context(|| {
            let context = glib::MainContext::default();
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let service = FakeService::start(&connect(&bus)).expect("the service");
            service.own_name(true);
            let client = connect(&bus);
            let args = (2i32, 3i32).to_variant();
            let sum = context.block_on(call(&client, AT, "Add", Some(&args))).expect("a reply");
            assert_eq!(sum.get::<(i32,)>(), Some((5,)));
            let failed = context.block_on(call_interactive(&client, AT, "Fail", None));
            assert_eq!(failed.map_err(|e| readable(&e)).err().as_deref(), Some("it failed"));
        });
    }

    #[test]
    fn a_call_on_a_proxy_goes_to_its_object() {
        on_main_context(|| {
            let context = glib::MainContext::default();
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let service = FakeService::start(&connect(&bus)).expect("the service");
            service.own_name(true);
            let making = crate::platform::dbus::proxy(
                &Bus::Given(connect(&bus)),
                AT,
                &gio::Cancellable::new(),
            );
            let proxy = context.block_on(making).expect("a proxy");
            let args = (4i32, 5i32).to_variant();
            let sum = context.block_on(call_on(&proxy, "Add", Some(&args))).expect("a reply");
            assert_eq!(sum.get::<(i32,)>(), Some((9,)));
        });
    }

    #[test]
    fn a_starting_call_tries_to_start_the_name() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let client = connect(&bus);
            let calling = call_starting(&client, AT, "Add", None);
            let e = glib::MainContext::default().block_on(calling).expect_err("no service");
            assert!(e.matches(gio::DBusError::ServiceUnknown), "{e}");
        });
    }

    #[test]
    fn a_name_without_an_owner_is_not_started() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let client = connect(&bus);
            let calling = call(&client, AT, "Add", None);
            let e = glib::MainContext::default().block_on(calling).expect_err("no owner");
            // Auto-starting would have failed with ServiceUnknown: no service file names it.
            assert!(e.matches(gio::DBusError::NameHasNoOwner), "{e}");
        });
    }
}
