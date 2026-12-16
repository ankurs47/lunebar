// Desktop notifications from the bar itself (diagnostics.md, "Failed-edit notification"): async
// calls to the session's notification daemon, which is never started for them.
use std::collections::HashMap;

use gtk::glib::variant::ToVariant;
use gtk::{gio, glib};

const NAME: &str = "org.freedesktop.Notifications";
const PATH: &str = "/org/freedesktop/Notifications";

/// Told a shown notification's id, or 0 when none could be shown.
pub(crate) type Shown = Box<dyn FnOnce(u32)>;

/// Shows and withdraws desktop notifications.
pub(crate) trait Notifier {
    /// Shows `summary` and `body` in place of notification `replaces` (0 for none).
    fn show(&self, replaces: u32, summary: &str, body: &str, shown: Shown);
    fn close(&self, id: u32);
}

/// `org.freedesktop.Notifications` on a bus.
pub(crate) struct DesktopNotifier {
    /// `None`: the session bus, which gio keeps once it's connected.
    connection: Option<gio::DBusConnection>,
}

impl DesktopNotifier {
    pub(crate) fn session() -> Self {
        Self { connection: None }
    }

    #[cfg(test)]
    pub(crate) fn on(connection: &gio::DBusConnection) -> Self {
        Self { connection: Some(connection.clone()) }
    }

    fn call(
        &self,
        method: &'static str,
        params: glib::Variant,
    ) -> impl Future<Output = Result<glib::Variant, glib::Error>> + 'static {
        let connection = self.connection.clone();
        async move {
            let connection = match connection {
                Some(connection) => connection,
                None => gio::bus_get_future(gio::BusType::Session).await?,
            };
            let flags = gio::DBusCallFlags::NO_AUTO_START;
            let call = connection.call_future(
                Some(NAME),
                PATH,
                NAME,
                method,
                Some(&params),
                None,
                flags,
                super::TIMEOUT_MS,
            );
            call.await
        }
    }
}

impl Notifier for DesktopNotifier {
    fn show(&self, replaces: u32, summary: &str, body: &str, shown: Shown) {
        let hints = HashMap::<String, glib::Variant>::new();
        let actions = Vec::<String>::new();
        let params = ("lunebar", replaces, "dialog-error", summary, body, actions, hints, -1_i32)
            .to_variant();
        let call = self.call("Notify", params);
        glib::spawn_future_local(async move {
            match call.await {
                Ok(reply) => shown(reply.get::<(u32,)>().map_or(0, |(id,)| id)),
                Err(e) => {
                    log::warn!(target: "config", "can't show a notification: {}", super::readable(&e));
                    shown(0);
                }
            }
        });
    }

    fn close(&self, id: u32) {
        let call = self.call("CloseNotification", (id,).to_variant());
        glib::spawn_future_local(async move {
            if let Err(e) = call.await {
                log::debug!(target: "config", "can't close notification {id}: {}", super::readable(&e));
            }
        });
    }
}

#[cfg(test)]
mod tests {
    use std::cell::RefCell;
    use std::rc::Rc;

    use super::*;
    use crate::testing::notifications::{Call, FakeDaemon};
    use crate::testing::{PrivateBus, connect, on_main_context, run_until};

    #[test]
    fn notifies_replaces_and_closes_over_the_bus() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let daemon = FakeDaemon::start(&connect(&bus));
            assert!(run_until(|| daemon.owns_name()));
            let notifier = DesktopNotifier::on(&connect(&bus));
            let id = Rc::new(RefCell::new(None));
            let sink = id.clone();
            notifier.show(7, "summary", "body", Box::new(move |n| *sink.borrow_mut() = Some(n)));
            assert!(run_until(|| id.borrow().is_some()));
            assert_eq!(*id.borrow(), Some(7));
            notifier.close(7);
            assert!(run_until(|| daemon.calls().len() == 2));
            let notify =
                Call::Notify { replaces: 7, summary: "summary".into(), body: "body".into() };
            assert_eq!(daemon.calls(), [notify, Call::Close(7)]);
        });
    }

    #[test]
    fn shows_nothing_without_a_daemon() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let notifier = DesktopNotifier::on(&connect(&bus));
            let id = Rc::new(RefCell::new(None));
            let sink = id.clone();
            notifier.show(0, "summary", "body", Box::new(move |n| *sink.borrow_mut() = Some(n)));
            assert!(run_until(|| id.borrow().is_some()));
            assert_eq!(*id.borrow(), Some(0));
        });
    }
}
