// logind's session and system actions (org.freedesktop.login1): what the user may do, from the
// manager's `Can*` methods, and the actions themselves. Lock goes to the caller's session, which
// tells its locker; the rest go to the manager, asking polkit interactively where it would.
use gtk::gio;
use gtk::glib::{self, variant::ToVariant};

use super::{Action, Can};
use crate::dbus::{self, Bus, Object};

pub(super) const NAME: &str = "org.freedesktop.login1";
pub(super) const MANAGER_PATH: &str = "/org/freedesktop/login1";
pub(super) const MANAGER: &str = "org.freedesktop.login1.Manager";
pub(crate) const SESSION: Object<'static> = Object {
    name: NAME,
    path: "/org/freedesktop/login1/session/auto",
    iface: "org.freedesktop.login1.Session",
};
const MANAGER_OBJECT: Object<'static> = Object { name: NAME, path: MANAGER_PATH, iface: MANAGER };

/// What logind allows; all `false` when it can't be asked.
pub async fn can(bus: &Bus) -> Can {
    let Ok(connection) = connect(bus).await else { return Can::default() };
    let ask = |method| allowed(&connection, method);
    Can {
        suspend: ask("CanSuspend").await,
        hibernate: ask("CanHibernate").await,
        reboot: ask("CanReboot").await,
        power_off: ask("CanPowerOff").await,
    }
}

/// Runs `action`; the error is a reason a person can read.
pub async fn act(bus: &Bus, action: Action) -> Result<(), String> {
    let connection = connect(bus).await?;
    let method = match action {
        Action::Lock => return call(&connection, SESSION, "Lock", None).await.map(drop),
        Action::Suspend => "Suspend",
        Action::Hibernate => "Hibernate",
        Action::Reboot => "Reboot",
        Action::PowerOff => "PowerOff",
    };
    let interactive = (true,).to_variant();
    call(&connection, MANAGER_OBJECT, method, Some(&interactive)).await.map(drop)
}

async fn connect(bus: &Bus) -> Result<gio::DBusConnection, String> {
    bus.connect().await.map_err(|e| dbus::readable(&e))
}

async fn allowed(connection: &gio::DBusConnection, method: &str) -> bool {
    let reply = call(connection, MANAGER_OBJECT, method, None).await;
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
    connection: &gio::DBusConnection,
    at: Object<'_>,
    method: &str,
    args: Option<&glib::Variant>,
) -> Result<glib::Variant, String> {
    let reply = dbus::call_interactive(connection, at, method, args).await;
    reply.map_err(|e| dbus::readable(&e))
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
