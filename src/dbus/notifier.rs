// Desktop notifications from the bar itself (diagnostics.md, "Failed-edit notification"): async
// calls to the session's notification daemon, which is never started for them.
use std::collections::HashMap;
use std::time::Duration;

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

    fn connection(&self) -> impl Future<Output = Result<gio::DBusConnection, String>> + 'static {
        let connection = self.connection.clone();
        async move {
            if let Some(connection) = connection {
                return Ok(connection);
            }
            let timeout = Duration::from_millis(super::TIMEOUT_MS.unsigned_abs().into());
            let bus = gio::bus_get_future(gio::BusType::Session);
            match glib::future_with_timeout(timeout, bus).await {
                Ok(connected) => connected.map_err(|e| super::readable(&e)),
                Err(_) => Err("the session bus didn't answer".into()),
            }
        }
    }
}

async fn call(
    connection: &gio::DBusConnection,
    method: &str,
    params: Option<glib::Variant>,
) -> Result<glib::Variant, String> {
    let flags = gio::DBusCallFlags::NO_AUTO_START;
    let call = connection.call_future(
        Some(NAME),
        PATH,
        NAME,
        method,
        params.as_ref(),
        None,
        flags,
        super::TIMEOUT_MS,
    );
    call.await.map_err(|e| super::readable(&e))
}

// `Notify`'s answer, the new id. A daemon announcing `body-markup` parses the body as Pango
// markup, so the error's `<`, `>` and `&` are escaped for it.
async fn notify(
    connection: gio::DBusConnection,
    replaces: u32,
    summary: String,
    body: String,
) -> Result<u32, String> {
    let capabilities = call(&connection, "GetCapabilities", None).await?;
    let markup = capabilities
        .get::<(Vec<String>,)>()
        .is_some_and(|(c,)| c.iter().any(|c| c == "body-markup"));
    let body = if markup { glib::markup_escape_text(&body).to_string() } else { body };
    let hints = HashMap::<String, glib::Variant>::new();
    let actions = Vec::<String>::new();
    let params = ("lunebar", replaces, "dialog-error", summary, body, actions, hints, -1_i32);
    let reply = call(&connection, "Notify", Some(params.to_variant())).await?;
    Ok(reply.get::<(u32,)>().map_or(0, |(id,)| id))
}

impl Notifier for DesktopNotifier {
    fn show(&self, replaces: u32, summary: &str, body: &str, shown: Shown) {
        let connection = self.connection();
        let (summary, body) = (summary.to_owned(), body.to_owned());
        glib::spawn_future_local(async move {
            let shown_id = match connection.await {
                Ok(connection) => notify(connection, replaces, summary, body).await,
                Err(e) => Err(e),
            };
            match shown_id {
                Ok(id) => shown(id),
                Err(e) => {
                    log::warn!(target: "config", "can't show a notification: {e}");
                    shown(0);
                }
            }
        });
    }

    fn close(&self, id: u32) {
        let connection = self.connection();
        glib::spawn_future_local(async move {
            let closed = match connection.await {
                Ok(connection) => {
                    call(&connection, "CloseNotification", Some((id,).to_variant())).await
                }
                Err(e) => Err(e),
            };
            if let Err(e) = closed {
                log::debug!(target: "config", "can't close notification {id}: {e}");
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
            let daemon = FakeDaemon::start(&connect(&bus), &[]);
            assert!(run_until(|| daemon.owns_name()));
            let notifier = DesktopNotifier::on(&connect(&bus));
            assert_eq!(shown(&notifier, 7, "a < b"), 7);
            notifier.close(7);
            assert!(run_until(|| daemon.calls().len() == 2));
            assert_eq!(daemon.calls(), [notify(7, "a < b"), Call::Close(7)]);
        });
    }

    #[test]
    fn escapes_the_body_for_a_daemon_reading_markup() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let daemon = FakeDaemon::start(&connect(&bus), &["body", "body-markup"]);
            assert!(run_until(|| daemon.owns_name()));
            let notifier = DesktopNotifier::on(&connect(&bus));
            assert_eq!(shown(&notifier, 0, "<anonymous> && x"), 1);
            assert_eq!(daemon.calls(), [notify(0, "&lt;anonymous&gt; &amp;&amp; x")]);
        });
    }

    // The id `show` gets, once it has.
    fn shown(notifier: &DesktopNotifier, replaces: u32, body: &str) -> u32 {
        let id = Rc::new(RefCell::new(None));
        let sink = id.clone();
        notifier.show(replaces, "summary", body, Box::new(move |n| *sink.borrow_mut() = Some(n)));
        assert!(run_until(|| id.borrow().is_some()));
        id.take().unwrap_or_default()
    }

    fn notify(replaces: u32, body: &str) -> Call {
        Call::Notify { replaces, summary: "summary".into(), body: body.into() }
    }

    #[test]
    fn shows_nothing_without_a_daemon() {
        on_main_context(|| {
            let Some(bus) = PrivateBus::start() else {
                println!("skipped: no dbus-daemon");
                return;
            };
            let notifier = DesktopNotifier::on(&connect(&bus));
            assert_eq!(shown(&notifier, 0, "body"), 0);
        });
    }
}
