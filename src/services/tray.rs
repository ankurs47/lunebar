// `svc.tray` (services.md): the StatusNotifierItems and their menus. Always on from the first access
// (apps registered with the host would lose their items if it stopped), so it has no feeds; that
// first access is what makes the bar a host, which apps take as a tray being shown, so nothing
// touches it before a widget reads it. Activating and reading a menu are async: an app may have
// no primary action, and a menu may have to be filled first.
use std::cell::RefCell;
use std::rc::Rc;

use super::published::Published;
use super::table::{Field, ItemMethod, Kind, Table};
use super::{AsyncResult, Service};
use crate::engine::{HostError, Value};
use crate::tray::{Backend, Item, MenuEntry, Request, Snapshot};

static TABLE: Table = Table {
    fields: &[Field::new("available", Kind::Value), Field::new("items", Kind::List)],
    methods: &[],
    item_methods: &[
        ItemMethod { list: "items", name: "secondary_activate", method: "secondary_activate_item" },
        ItemMethod { list: "items", name: "scroll", method: "scroll_item" },
        ItemMethod { list: "items", name: "click_menu", method: "click_menu" },
    ],
    item_writes: &[],
    async_methods: &[],
    async_item_methods: &[
        ItemMethod { list: "items", name: "activate", method: "activate_item" },
        ItemMethod { list: "items", name: "menu", method: "menu_of" },
    ],
};

pub struct TrayService {
    backend: RefCell<Rc<dyn Backend>>,
    published: Rc<Published>,
}

impl TrayService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        let service = Rc::new(Self {
            published: Published::new(&TABLE, values(&Snapshot::default())),
            backend: RefCell::new(backend.clone()),
        });
        service.use_backend(backend);
        service
    }

    /// Swaps the backend: tests fake the apps with it.
    pub fn use_backend(self: &Rc<Self>, backend: Rc<dyn Backend>) {
        let weak = Rc::downgrade(self);
        backend.listen(Rc::new(move || {
            if let Some(s) = weak.upgrade() {
                s.republish();
            }
        }));
        self.backend.replace(backend);
        self.republish();
    }

    fn backend(&self) -> Rc<dyn Backend> {
        self.backend.borrow().clone()
    }

    fn republish(&self) {
        self.published.publish(values(&self.backend().snapshot()));
    }
}

impl Service for TrayService {
    fn published(&self) -> &Rc<Published> {
        &self.published
    }

    fn call(&self, method: &str, args: &[Value]) -> Result<Value, HostError> {
        let request = request(method, args)?;
        let outcome = self.backend().send(request);
        let action = action(method).to_owned();
        gtk::glib::spawn_future_local(async move {
            if let Err(e) = outcome.await {
                log::warn!(target: "tray", "{action}: {e}");
            }
        });
        Ok(Value::Null)
    }

    fn call_async(&self, method: &str, args: &[Value]) -> AsyncResult {
        let id = match item_id(method, args) {
            Ok(id) => id,
            Err(e) => return Box::pin(std::future::ready(Err(e))),
        };
        match method {
            "activate_item" => {
                let outcome = self.backend().send(Request::Activate(id));
                Box::pin(async move {
                    outcome
                        .await
                        .map(|()| Value::Null)
                        .map_err(|e| HostError::action_failed("tray", "activate", e))
                })
            }
            "menu_of" => {
                let parent = match args.get(1) {
                    None | Some(Value::Null) => Some(0),
                    Some(v) => v.as_i64().and_then(|p| i32::try_from(p).ok()),
                };
                let Some(parent) = parent else {
                    let error = HostError::invalid("tray: menu: an entry's id, or nothing");
                    return Box::pin(std::future::ready(Err(error)));
                };
                let outcome = self.backend().menu(&id, parent);
                Box::pin(async move {
                    let entries =
                        outcome.await.map_err(|e| HostError::action_failed("tray", "menu", e))?;
                    Ok(Value::Array(entries.iter().map(entry).collect()))
                })
            }
            _ => Box::pin(std::future::ready(Err(HostError::invalid(format!(
                "tray: no method '{method}'"
            ))))),
        }
    }
}

// The request a sync item method makes.
fn request(method: &str, args: &[Value]) -> Result<Request, HostError> {
    let item = item_id(method, args)?;
    Ok(match method {
        "secondary_activate_item" => Request::SecondaryActivate(item),
        "scroll_item" => {
            let (delta, vertical) = match args.get(1).and_then(Value::as_str) {
                Some("up") => (-1, true),
                Some("down") => (1, true),
                Some("left") => (-1, false),
                Some("right") => (1, false),
                _ => {
                    return Err(HostError::invalid(
                        "tray: scroll: 'up', 'down', 'left' or 'right'",
                    ));
                }
            };
            Request::Scroll { item, delta, vertical }
        }
        "click_menu" => {
            let entry = args.get(1).and_then(Value::as_i64).and_then(|e| i32::try_from(e).ok());
            let entry =
                entry.ok_or_else(|| HostError::invalid("tray: click_menu: an entry's id"))?;
            Request::ClickMenu { item, entry }
        }
        _ => return Err(HostError::invalid(format!("tray: no method '{method}'"))),
    })
}

fn item_id(method: &str, args: &[Value]) -> Result<String, HostError> {
    args.first()
        .and_then(Value::as_str)
        .map(str::to_owned)
        .ok_or_else(|| HostError::invalid(format!("tray: {}: an item's id first", action(method))))
}

// What a message names the method as.
fn action(method: &str) -> &str {
    method.strip_suffix("_item").unwrap_or(method)
}

// The fields' values in the table's order.
fn values(s: &Snapshot) -> Vec<Value> {
    vec![s.available.into(), Value::Array(s.items.iter().map(item).collect())]
}

fn optional(s: Option<&str>) -> Value {
    s.map_or(Value::Null, Value::from)
}

fn item(i: &Item) -> Value {
    Value::object([
        ("id", i.id.as_str().into()),
        ("sni_id", optional(i.sni_id.as_deref())),
        ("title", optional(i.title.as_deref())),
        ("icon", optional(i.icon.as_deref())),
        ("status", i.status.into()),
        ("tooltip", optional(i.tooltip.as_deref())),
        ("has_menu", i.has_menu.into()),
        ("menu_only", i.menu_only.into()),
    ])
}

fn entry(e: &MenuEntry) -> Value {
    Value::object([
        ("id", e.id.into()),
        ("label", e.label.as_str().into()),
        ("icon", optional(e.icon.as_deref())),
        ("enabled", e.enabled.into()),
        ("separator", e.separator.into()),
        ("toggle", optional(e.toggle)),
        ("checked", e.checked.into()),
        ("submenu", e.submenu.into()),
        ("children", Value::Array(e.children.iter().map(entry).collect())),
    ])
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::on_main_context;
    use crate::tray::fake::Fake;
    use futures_util::FutureExt;

    fn faked() -> (Rc<TrayService>, Rc<Fake>) {
        let fake = Rc::new(Fake::default());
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
        (TrayService::new(fake.clone()), fake)
    }

    fn settled(future: AsyncResult) -> Result<Value, HostError> {
        future.now_or_never().expect("settled at once")
    }

    #[test]
    fn items_are_published_in_order() {
        let (service, _) = faked();
        let values = service.published.values();
        assert_eq!(*values.get("available"), Value::from(true));
        let Value::Array(items) = values.get("items") else { panic!("items") };
        assert_eq!(*items[1].get("id"), Value::from("b/x"));
        assert_eq!(*items[0].get("status"), Value::from("active"));
    }

    #[test]
    fn activating_an_item_without_an_action_rejects() {
        let (service, _) = faked();
        assert_eq!(settled(service.call_async("activate_item", &["a/x".into()])), Ok(Value::Null));
        let error =
            settled(service.call_async("activate_item", &["b/x".into()])).expect_err("inert");
        assert!(error.message.starts_with("tray: activate: "), "{}", error.message);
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
}
