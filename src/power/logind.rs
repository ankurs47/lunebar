// logind's session and system actions (org.freedesktop.login1): what the user may do, from the
// manager's `Can*` methods, and the actions themselves. Lock goes to the caller's session, which
// tells its locker; the rest go to the manager, asking polkit interactively where it would.
use gtk::gio;
use gtk::glib::{self, variant::ToVariant};

use super::{Action, Can};
use crate::dbus;

pub(super) const NAME: &str = "org.freedesktop.login1";
pub(super) const MANAGER_PATH: &str = "/org/freedesktop/login1";
pub(super) const MANAGER: &str = "org.freedesktop.login1.Manager";
const SESSION_PATH: &str = "/org/freedesktop/login1/session/auto";
const SESSION: &str = "org.freedesktop.login1.Session";

/// What logind allows; all `false` when it can't be asked.
pub async fn can() -> Can {
    let Ok(bus) = system_bus().await else { return Can::default() };
    let ask = |method| allowed(&bus, method);
    Can {
        suspend: ask("CanSuspend").await,
        hibernate: ask("CanHibernate").await,
        reboot: ask("CanReboot").await,
        power_off: ask("CanPowerOff").await,
    }
}

/// Runs `action`; the error is a reason a person can read.
pub async fn act(action: Action) -> Result<(), String> {
    let bus = system_bus().await?;
    let method = match action {
        Action::Lock => return call(&bus, SESSION_PATH, SESSION, "Lock", None).await.map(drop),
        Action::Suspend => "Suspend",
        Action::Hibernate => "Hibernate",
        Action::Reboot => "Reboot",
        Action::PowerOff => "PowerOff",
    };
    let interactive = (true,).to_variant();
    call(&bus, MANAGER_PATH, MANAGER, method, Some(&interactive)).await.map(drop)
}

async fn system_bus() -> Result<gio::DBusConnection, String> {
    gio::bus_get_future(gio::BusType::System).await.map_err(|e| dbus::readable(&e))
}

async fn allowed(bus: &gio::DBusConnection, method: &str) -> bool {
    let reply = call(bus, MANAGER_PATH, MANAGER, method, None).await;
    match reply.map(|r| r.get::<(String,)>()) {
        Ok(Some((answer,))) => permits(&answer),
        Ok(None) => false,
        Err(e) => {
            log::warn!(target: "power", "can't ask logind {method}: {e}");
            false
        }
    }
}

// `challenge` means polkit asks first, which still lets the user do it.
fn permits(answer: &str) -> bool {
    matches!(answer, "yes" | "challenge")
}

async fn call(
    bus: &gio::DBusConnection,
    path: &str,
    iface: &str,
    method: &str,
    args: Option<&glib::Variant>,
) -> Result<glib::Variant, String> {
    let flags =
        gio::DBusCallFlags::NO_AUTO_START | gio::DBusCallFlags::ALLOW_INTERACTIVE_AUTHORIZATION;
    let reply =
        bus.call_future(Some(NAME), path, iface, method, args, None, flags, dbus::TIMEOUT_MS);
    reply.await.map_err(|e| dbus::readable(&e))
}

#[cfg(test)]
mod tests {
    use super::permits;

    #[test]
    fn yes_and_challenge_permit_and_the_rest_dont() {
        assert!(permits("yes") && permits("challenge"));
        assert!(!permits("no") && !permits("na") && !permits(""));
    }
}
