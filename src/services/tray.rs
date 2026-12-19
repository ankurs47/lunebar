// `svc.tray` (services.md): the StatusNotifierItems and their menus. Always on from the first
// access (apps registered with the host would lose their items if it stopped): its one feed is held
// for good. That first access is what makes the bar a host, which apps take as a tray being shown,
// so nothing touches it before a widget reads it. Activating and reading a menu are async: an app
// may have no primary action, and a menu may have to be filled first.
use std::rc::Rc;

use super::backed::Backed;
use super::feeds::{Feeds, Lease};
use super::published::Published;
use super::table::{Field, ItemMethod, Kind, Table};
use super::{AsyncResult, Service, failed, id_arg};
use crate::engine::{HostError, Value};
use crate::tray::{Backend, Item, MenuEntry, Request, Snapshot};

static TABLE: Table = Table {
    name: "tray",
    fields: &[
        Field::new("available", Kind::Value).feed("tray"),
        Field::new("items", Kind::List).feed("tray"),
    ],
    item_methods: &[
        ItemMethod { list: "items", name: "secondary_activate", method: "secondary_activate_item" },
        ItemMethod { list: "items", name: "scroll", method: "scroll_item" },
        ItemMethod { list: "items", name: "click_menu", method: "click_menu" },
    ],
    async_item_methods: &[
        ItemMethod { list: "items", name: "activate", method: "activate_item" },
        ItemMethod { list: "items", name: "menu", method: "menu_of" },
    ],
    ..Table::NONE
};

pub struct TrayService {
    backed: Rc<Backed<dyn Backend>>,
    /// The `tray` feed, held for good.
    _always_on: Option<Lease>,
}

impl TrayService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        let backed = Backed::new(&TABLE, backend, |feeds| feeds.running("tray"), values);
        Rc::new(Self { _always_on: backed.feeds().acquire("tray"), backed })
    }

    /// Swaps the backend: tests fake the apps with it.
    pub fn use_backend(&self, backend: Rc<dyn Backend>) {
        self.backed.use_backend(backend);
    }
}

impl Service for TrayService {
    fn published(&self) -> &Rc<Published> {
        self.backed.published()
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(self.backed.feeds())
    }

    fn call(&self, method: &str, args: &[Value]) -> Result<Value, HostError> {
        let request = request(method, args)?;
        let outcome = self.backed.backend().send(request);
        let action = action(method).to_owned();
        gtk::glib::spawn_future_local(async move {
            if let Err(e) = outcome.await {
                log::warn!(target: "tray", "{action}: {e}");
            }
        });
        Ok(Value::Null)
    }

    fn call_async(&self, method: &str, args: &[Value]) -> AsyncResult {
        let result = match method {
            "activate_item" => item_id(method, args).map(|id| self.activate(&id)),
            "menu_of" => item_id(method, args).and_then(|id| self.menu(&id, args.get(1))),
            _ => Err(HostError::invalid(format!("tray: no method '{method}'"))),
        };
        result.unwrap_or_else(failed)
    }
}

impl TrayService {
    fn activate(&self, id: &str) -> AsyncResult {
        let outcome = self.backed.backend().activate(id);
        Box::pin(async move {
            outcome
                .await
                .map(Value::from)
                .map_err(|e| crate::services::action_failed("tray", "activate", e))
        })
    }

    // The entries under `parent`, an entry's id; the root's without one.
    fn menu(&self, id: &str, parent: Option<&Value>) -> Result<AsyncResult, HostError> {
        let parent = match parent {
            None | Some(Value::Null) => Some(0),
            Some(v) => v.as_i64().and_then(|p| i32::try_from(p).ok()),
        };
        let parent =
            parent.ok_or_else(|| HostError::invalid("tray: menu: an entry's id, or nothing"))?;
        let outcome = self.backed.backend().menu(id, parent);
        Ok(Box::pin(async move {
            let entries =
                outcome.await.map_err(|e| crate::services::action_failed("tray", "menu", e))?;
            Ok(Value::Array(entries.iter().map(entry).collect()))
        }))
    }
}

// The request a sync item method makes.
fn request(method: &str, args: &[Value]) -> Result<Request, HostError> {
    match method {
        "secondary_activate_item" => item_id(method, args).map(Request::SecondaryActivate),
        "scroll_item" => {
            let item = item_id(method, args)?;
            let (delta, vertical) = scroll_direction(args.get(1))?;
            Ok(Request::Scroll { item, delta, vertical })
        }
        "click_menu" => {
            let item = item_id(method, args)?;
            let entry = args.get(1).and_then(Value::as_i64).and_then(|e| i32::try_from(e).ok());
            let entry =
                entry.ok_or_else(|| HostError::invalid("tray: click_menu: an entry's id"))?;
            Ok(Request::ClickMenu { item, entry })
        }
        _ => Err(HostError::invalid(format!("tray: no method '{method}'"))),
    }
}

// A scroll's step and whether it's vertical.
fn scroll_direction(direction: Option<&Value>) -> Result<(i32, bool), HostError> {
    match direction.and_then(Value::as_str) {
        Some("up") => Ok((-1, true)),
        Some("down") => Ok((1, true)),
        Some("left") => Ok((-1, false)),
        Some("right") => Ok((1, false)),
        _ => Err(HostError::invalid("tray: scroll: 'up', 'down', 'left' or 'right'")),
    }
}

fn item_id(method: &str, args: &[Value]) -> Result<String, HostError> {
    id_arg("tray", action(method), args, 0).map(str::to_owned)
}

// What a message names the method as.
fn action(method: &str) -> &str {
    match method {
        "menu_of" => "menu",
        _ => method.strip_suffix("_item").unwrap_or(method),
    }
}

// The fields' values in the table's order.
fn values(s: &Snapshot) -> Vec<Value> {
    vec![s.available.into(), Value::Array(s.items.iter().map(item).collect())]
}

fn item(i: &Item) -> Value {
    Value::object([
        ("id", i.id.as_str().into()),
        ("sni_id", Value::from(i.sni_id.as_deref())),
        ("title", Value::from(i.title.as_deref())),
        ("icon", Value::from(i.icon.as_deref())),
        ("status", i.status.into()),
        ("tooltip", Value::from(i.tooltip.as_deref())),
        ("has_menu", i.has_menu.into()),
        ("menu_only", i.menu_only.into()),
    ])
}

fn entry(e: &MenuEntry) -> Value {
    Value::object([
        ("id", e.id.into()),
        ("label", e.label.as_str().into()),
        ("icon", Value::from(e.icon.as_deref())),
        ("enabled", e.enabled.into()),
        ("separator", e.separator.into()),
        ("toggle", Value::from(e.toggle)),
        ("checked", e.checked.into()),
        ("submenu", e.submenu.into()),
        ("children", Value::Array(e.children.iter().map(entry).collect())),
    ])
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::typedefs::assert_typedefs_match;
    use crate::testing::{on_main_context, settled};
    use crate::tray::fake::Fake;

    fn faked() -> (Rc<TrayService>, Rc<Fake>) {
        let fake = Rc::new(Fake::default());
        let service = TrayService::new(fake.clone());
        let item = |id: &str| Value::object([("id", id.into()), ("has_menu", true.into())]);
        let menu = Value::Array(vec![Value::object([
            ("id", 1i64.into()),
            ("label", "More".into()),
            (
                "children",
                Value::Array(vec![Value::object([("id", 2i64.into()), ("label", "Quit".into())])]),
            ),
        ])]);
        fake.set(&Value::object([
            (
                "items",
                Value::Array(vec![
                    item("a/x"),
                    Value::object([("id", "b/x".into()), ("activates", false.into())]),
                ]),
            ),
            ("menus", Value::object([("a/x", menu)])),
        ]));
        (service, fake)
    }

    #[test]
    fn a_swapped_out_service_and_backend_are_freed() {
        let (service, fake) = faked();
        let (weak_service, weak_fake) = (Rc::downgrade(&service), Rc::downgrade(&fake));
        drop(fake);
        service.use_backend(Rc::new(Fake::default()));
        assert!(weak_fake.upgrade().is_none(), "the swapped-out backend is freed");
        drop(service);
        assert!(weak_service.upgrade().is_none());
    }

    #[test]
    fn its_feed_can_be_acquired_by_a_reader() {
        let (service, _fake) = faked();
        let feeds = service.feeds().expect("the tray feed is the service's");
        assert!(feeds.acquire("tray").is_some(), "svc.tray reads take a lease on it");
    }

    #[test]
    fn the_backend_is_followed_for_good_and_a_swapped_out_one_is_stopped() {
        let (service, fake) = faked();
        assert!(fake.following(), "followed from the start, with no reader");
        let new = Rc::new(Fake::default());
        service.use_backend(new.clone());
        assert!(!fake.following() && new.following());
    }

    #[test]
    fn items_are_published_in_order() {
        let (service, _) = faked();
        let values = service.backed.published().values();
        assert_eq!(*values.get("available"), Value::from(true));
        let Value::Array(items) = values.get("items") else { panic!("items") };
        assert_eq!(*items[1].get("id"), Value::from("b/x"));
        assert_eq!(*items[0].get("status"), Value::from("active"));
    }

    #[test]
    fn activating_says_whether_the_item_had_an_action() {
        let (service, _) = faked();
        let activate = |id: &str| settled(service.call_async("activate_item", &[id.into()]));
        assert_eq!(activate("a/x"), Ok(Value::from(true)));
        assert_eq!(activate("b/x"), Ok(Value::from(false)), "libappindicator's have none");
    }

    #[test]
    fn menus_are_read_whole_or_under_an_entry() {
        let (service, _) = faked();
        let Ok(Value::Array(root)) = settled(service.call_async("menu_of", &["a/x".into()])) else {
            panic!("a menu")
        };
        assert_eq!(*root[0].get("submenu"), Value::from(true));
        let Ok(Value::Array(sub)) =
            settled(service.call_async("menu_of", &["a/x".into(), 1i64.into()]))
        else {
            panic!("a submenu")
        };
        assert_eq!(*sub[0].get("label"), Value::from("Quit"));
        assert!(settled(service.call_async("menu_of", &["b/x".into()])).is_err());
        assert!(settled(service.call_async("menu_of", &["a/x".into(), "1".into()])).is_err());
    }

    #[test]
    fn errors_name_the_method_before_the_argument_and_the_action_by_its_message_name() {
        let (service, _) = faked();
        let unknown = settled(service.call_async("nope", &[])).expect_err("no such method");
        assert!(unknown.to_string().contains("no method 'nope'"), "{unknown}");
        let missing = settled(service.call_async("menu_of", &[])).expect_err("no id");
        assert!(missing.to_string().contains("menu:"), "{missing}");
        let unknown = service.call("nope", &[]).expect_err("no such method");
        assert!(unknown.to_string().contains("no method 'nope'"), "{unknown}");
        assert_eq!(action("menu_of"), "menu");
        assert_eq!(action("activate_item"), "activate");
    }

    #[test]
    fn sync_methods_send_requests_and_check_their_arguments() {
        on_main_context(|| {
            let (service, fake) = faked();
            service.call("scroll_item", &["a/x".into(), "up".into()]).expect("a scroll");
            service.call("click_menu", &["a/x".into(), 2i64.into()]).expect("a click");
            service.call("secondary_activate_item", &["a/x".into()]).expect("an action");
            assert!(service.call("scroll_item", &["a/x".into(), 3i64.into()]).is_err());
            assert!(service.call("click_menu", &["a/x".into()]).is_err());
            assert_eq!(
                fake.take_requests(),
                [
                    Request::Scroll { item: "a/x".into(), delta: -1, vertical: true },
                    Request::ClickMenu { item: "a/x".into(), entry: 2 },
                    Request::SecondaryActivate("a/x".into()),
                ]
            );
        });
    }

    #[test]
    fn the_svc_js_typedefs_name_what_it_publishes() {
        let (service, _) = faked();
        assert_typedefs_match(service.backed.published());
    }
}
