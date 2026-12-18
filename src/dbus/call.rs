// Method calls without a proxy: never starting the daemon, and answered within the call timeout.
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
    use crate::dbus::readable;
    use crate::fakes::bus::{FakeService, NAME, PATH, PrivateBus};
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
