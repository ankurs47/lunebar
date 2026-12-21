// A tray backend for tests and `lunebar --test`: the test sets the items and their menus, and reads
// back the requests sent. An item set with `activates: false` has no primary action, as
// libappindicator's apps haven't.
use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

use super::{ActivateOutcome, Backend, Item, MenuEntry, MenuOutcome, Outcome, Request, Snapshot};
use crate::services::core::source::{FakeSource, Source};
use crate::value::Value;

#[derive(Default)]
pub struct Fake {
    source: FakeSource<Snapshot, bool, Request>,
    /// Each item's menu, by item id.
    menus: RefCell<HashMap<String, Vec<MenuEntry>>>,
    /// Items without a primary action.
    inert: RefCell<Vec<String>>,
}

impl Fake {
    /// Takes a test's `{ available, items, menus }`, as if apps sent it.
    pub fn set(&self, v: &Value) {
        let items = v.get("items").items();
        *self.inert.borrow_mut() = items
            .iter()
            .filter(|i| i.get("activates").as_bool() == Some(false))
            .filter_map(|i| i.string("id"))
            .collect();
        *self.menus.borrow_mut() = match v.get("menus") {
            Value::Object(menus) => menus.iter().map(|(id, m)| (id.clone(), entries(m))).collect(),
            _ => HashMap::new(),
        };
        self.source.set(Snapshot {
            available: v.get("available").as_bool().unwrap_or(true),
            items: items.iter().map(item_of).collect(),
        });
    }

    /// Whether the service follows it.
    pub fn following(&self) -> bool {
        self.source.following()
    }

    /// The requests sent since the last call, oldest first.
    pub fn take_requests(&self) -> Vec<Request> {
        self.source.take_requests()
    }
}

impl Source for Fake {
    type Snapshot = Snapshot;
    type Follow = bool;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.source.listen(on_change);
    }

    fn follow(&self, follow: bool) {
        self.source.follow(follow);
    }

    fn snapshot(&self) -> Snapshot {
        self.source.snapshot()
    }
}

impl Backend for Fake {
    fn send(&self, request: Request) -> Outcome {
        self.source.record(request);
        Box::pin(std::future::ready(Ok(())))
    }

    fn activate(&self, item: &str) -> ActivateOutcome {
        let has_action = !self.inert.borrow().iter().any(|id| id == item);
        self.source.record(Request::Activate(item.to_owned()));
        Box::pin(std::future::ready(Ok(has_action)))
    }

    fn menu(&self, item: &str, parent: i32) -> MenuOutcome {
        let menus = self.menus.borrow();
        let found = menus.get(item).map(|m| under(m, parent).unwrap_or_default());
        Box::pin(std::future::ready(found.ok_or_else(|| "it has no menu".to_owned())))
    }
}

// The entries under `parent`: the root's for 0.
fn under(entries: &[MenuEntry], parent: i32) -> Option<Vec<MenuEntry>> {
    if parent == 0 {
        return Some(entries.to_vec());
    }
    entries.iter().find_map(|e| {
        if e.id == parent { Some(e.children.clone()) } else { under(&e.children, parent) }
    })
}

fn item_of(v: &Value) -> Item {
    Item {
        id: v.string("id").unwrap_or_default(),
        sni_id: v.string("sni_id"),
        title: v.string("title"),
        icon: v.string("icon"),
        status: v.known("status", &["active", "passive", "attention"], "active"),
        tooltip: v.string("tooltip"),
        has_menu: v.get("has_menu").as_bool().unwrap_or(false),
        menu_only: v.get("menu_only").as_bool().unwrap_or(false),
    }
}

fn entries(v: &Value) -> Vec<MenuEntry> {
    v.items().iter().map(entry).collect()
}

fn entry(v: &Value) -> MenuEntry {
    let children = entries(v.get("children"));
    let toggle = match v.get("toggle").as_str() {
        Some("check") => Some("check"),
        Some("radio") => Some("radio"),
        _ => None,
    };
    MenuEntry {
        id: v.get("id").as_i64().and_then(|i| i32::try_from(i).ok()).unwrap_or(0),
        label: v.string("label").unwrap_or_default(),
        icon: v.string("icon"),
        enabled: v.get("enabled").as_bool().unwrap_or(true),
        separator: v.get("separator").as_bool().unwrap_or(false),
        toggle,
        checked: v.get("checked").as_bool().unwrap_or(false),
        submenu: v.get("submenu").as_bool().unwrap_or(!children.is_empty()),
        children,
    }
}
