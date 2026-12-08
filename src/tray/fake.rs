// A tray backend for tests and `lunebar --test`: the test sets the items and their menus, and reads
// back the requests sent. An item set with `activates: false` fails `Activate`, as apps without a
// primary action do.
use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

use super::{Backend, Item, MenuEntry, MenuOutcome, Outcome, Request, Snapshot};
use crate::engine::Value;
use crate::source::{FakeSource, Source};

#[derive(Default)]
pub struct Fake {
    source: FakeSource<Snapshot, (), Request>,
    /// Each item's menu, by item id.
    menus: RefCell<HashMap<String, Vec<MenuEntry>>>,
    /// Items without a primary action.
    inert: RefCell<Vec<String>>,
}

impl Fake {
    /// Takes a test's `{ available, items, menus }`, as if apps sent it.
    pub fn set(&self, v: &Value) {
        let items = list(v.get("items"));
        *self.inert.borrow_mut() = items
            .iter()
            .filter(|i| i.get("activates").as_bool() == Some(false))
            .filter_map(|i| i.get("id").as_str().map(str::to_owned))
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

    /// The requests sent since the last call, oldest first.
    pub fn take_requests(&self) -> Vec<Request> {
        self.source.take_requests()
    }
}

impl Source for Fake {
    type Snapshot = Snapshot;
    type Follow = ();

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.source.listen(on_change);
    }

    fn snapshot(&self) -> Snapshot {
        self.source.snapshot()
    }
}

impl Backend for Fake {
    fn send(&self, request: Request) -> Outcome {
        let result = match &request {
            Request::Activate(id) if self.inert.borrow().contains(id) => {
                Err("No such method 'Activate'".to_owned())
            }
            _ => Ok(()),
        };
        self.source.record(request);
        Box::pin(std::future::ready(result))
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

fn list(v: &Value) -> &[Value] {
    match v {
        Value::Array(items) => items,
        _ => &[],
    }
}

fn item_of(v: &Value) -> Item {
    let string = |key| v.get(key).as_str().map(str::to_owned);
    let status = match v.get("status").as_str() {
        Some("passive") => "passive",
        Some("attention") => "attention",
        _ => "active",
    };
    Item {
        id: string("id").unwrap_or_default(),
        sni_id: string("sni_id"),
        title: string("title"),
        icon: string("icon"),
        status,
        tooltip: string("tooltip"),
        has_menu: v.get("has_menu").as_bool().unwrap_or(false),
        menu_only: v.get("menu_only").as_bool().unwrap_or(false),
    }
}

fn entries(v: &Value) -> Vec<MenuEntry> {
    list(v).iter().map(entry).collect()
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
        label: v.get("label").as_str().unwrap_or_default().to_owned(),
        icon: v.get("icon").as_str().map(str::to_owned),
        enabled: v.get("enabled").as_bool().unwrap_or(true),
        separator: v.get("separator").as_bool().unwrap_or(false),
        toggle,
        checked: v.get("checked").as_bool().unwrap_or(false),
        submenu: v.get("submenu").as_bool().unwrap_or(!children.is_empty()),
        children,
    }
}
