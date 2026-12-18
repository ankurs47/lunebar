// A service's field table (architecture.md, "Service base"): its fields, methods and its items'
// methods, declared once. The JS wrapper builds the service object from it.
use crate::engine::Value;

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Kind {
    /// Never changes while a runtime runs: a plain value in JS.
    Constant,
    /// A signal of a plain value.
    Value,
    /// A signal of an array of live items, each an object with an `id`.
    List,
    /// An item of the list named here, by `id`, or null: a signal of that live item.
    Item(&'static str),
    /// A live record: an object with the same keys always, each a signal of its own in JS
    /// (`svc.system.memory.percent`), so a change to one key wakes only its readers.
    Record,
}

pub struct Field {
    pub name: &'static str,
    pub kind: Kind,
    /// The feed that fills it (services.md, "Lifecycle"); none for an always-on service's fields.
    /// A list's items' fields belong to the list's feed.
    pub feed: Option<&'static str>,
    /// A writable signal in JS: a write goes to `Service::write`.
    pub writable: bool,
}

impl Field {
    pub const fn new(name: &'static str, kind: Kind) -> Self {
        Self { name, kind, feed: None, writable: false }
    }

    pub const fn feed(self, feed: &'static str) -> Self {
        Self { feed: Some(feed), ..self }
    }

    pub const fn writable(self) -> Self {
        Self { writable: true, ..self }
    }
}

/// A method on a list's items, called as the service's `method` with the item's id first:
/// `workspace.focus()` is `focus_workspace(workspace.id)`.
pub struct ItemMethod {
    pub list: &'static str,
    pub name: &'static str,
    pub method: &'static str,
}

/// A writable field of a list's items: `sink.volume.set(50)`.
pub struct ItemField {
    pub list: &'static str,
    pub name: &'static str,
}

/// The options a method takes as its last argument (`network.join({ password })`, the item's id going first), checked
/// before the call: what the method is called in messages, and its string options.
pub struct MethodOptions {
    pub method: &'static str,
    pub api: &'static str,
    pub strings: &'static [&'static str],
}

pub struct Table {
    /// The service's name, `svc.<name>`, for errors.
    pub name: &'static str,
    pub fields: &'static [Field],
    /// The methods on the service object.
    pub methods: &'static [&'static str],
    pub item_methods: &'static [ItemMethod],
    pub item_writes: &'static [ItemField],
    /// Methods whose outcome matters: they return a Promise (services.md, "Methods: sync or
    /// async"), through `Service::call_async`.
    pub async_methods: &'static [&'static str],
    pub async_item_methods: &'static [ItemMethod],
    /// Intents no read implies, each a feed with no fields that runs while JS holds it
    /// (`svc.brightness.hold('live')`, services.md, "Lifecycle").
    pub holds: &'static [&'static str],
    pub method_options: &'static [MethodOptions],
}

impl Table {
    /// Nothing: a table spells out what it has, then `..Table::NONE`.
    pub const NONE: Table = Table {
        name: "",
        fields: &[],
        methods: &[],
        item_methods: &[],
        item_writes: &[],
        async_methods: &[],
        async_item_methods: &[],
        holds: &[],
        method_options: &[],
    };

    /// The table as the JS wrapper reads it: `{ fields: [{ name, kind, list, feed, writable }],
    /// methods, item_methods: [{ list, name, method }], item_writes: [{ list, name }],
    /// async_methods, async_item_methods, holds, method_options: [{ method, api, strings }] }`.
    pub fn to_value(&self) -> Value {
        let names = |list: &[&str]| Value::Array(list.iter().map(|&m| m.into()).collect());
        let item_methods = |list: &[ItemMethod]| {
            let one = |m: &ItemMethod| {
                Value::object([
                    ("list", m.list.into()),
                    ("name", m.name.into()),
                    ("method", m.method.into()),
                ])
            };
            Value::Array(list.iter().map(one).collect())
        };
        let item_write =
            |f: &ItemField| Value::object([("list", f.list.into()), ("name", f.name.into())]);
        let options = |o: &MethodOptions| {
            Value::object([
                ("method", o.method.into()),
                ("api", o.api.into()),
                ("strings", names(o.strings)),
            ])
        };
        Value::object([
            ("fields", Value::Array(self.fields.iter().map(field_value).collect())),
            ("methods", names(self.methods)),
            ("item_methods", item_methods(self.item_methods)),
            ("item_writes", Value::Array(self.item_writes.iter().map(item_write).collect())),
            ("async_methods", names(self.async_methods)),
            ("async_item_methods", item_methods(self.async_item_methods)),
            ("holds", names(self.holds)),
            ("method_options", Value::Array(self.method_options.iter().map(options).collect())),
        ])
    }

    pub fn field(&self, name: &str) -> Option<&Field> {
        self.fields.iter().find(|f| f.name == name)
    }

    /// The feeds the fields name, each once, in table order, then the holds.
    pub fn feeds(&self) -> Vec<&'static str> {
        let mut feeds = Vec::new();
        let named = self.fields.iter().filter_map(|f| f.feed);
        for feed in named.chain(self.holds.iter().copied()) {
            if !feeds.contains(&feed) {
                feeds.push(feed);
            }
        }
        feeds
    }
}

fn field_value(f: &Field) -> Value {
    let (kind, list) = match f.kind {
        Kind::Constant => ("constant", Value::Null),
        Kind::Value => ("value", Value::Null),
        Kind::List => ("list", Value::Null),
        Kind::Item(list) => ("item", list.into()),
        Kind::Record => ("record", Value::Null),
    };
    Value::object([
        ("name", f.name.into()),
        ("kind", kind.into()),
        ("list", list),
        ("feed", f.feed.into()),
        ("writable", f.writable.into()),
    ])
}

#[cfg(test)]
mod tests {
    use super::*;

    static TABLE: Table = Table {
        name: "test",
        fields: &[
            Field::new("available", Kind::Value).feed("a"),
            Field::new("level", Kind::Value).feed("b").writable(),
            Field::new("items", Kind::List).feed("a"),
            Field::new("name", Kind::Constant),
        ],
        item_writes: &[ItemField { list: "items", name: "level" }],
        async_methods: &["scan"],
        async_item_methods: &[ItemMethod { list: "items", name: "join", method: "join_item" }],
        holds: &["live"],
        method_options: &[MethodOptions {
            method: "join_item",
            api: "test.join",
            strings: &["key"],
        }],
        ..Table::NONE
    };

    #[test]
    fn feeds_are_listed_once_in_order_then_holds() {
        assert_eq!(TABLE.feeds(), ["a", "b", "live"]);
        assert_eq!(*TABLE.to_value().get("holds"), Value::Array(vec!["live".into()]));
    }

    #[test]
    fn the_js_table_carries_method_options() {
        let value = TABLE.to_value();
        let Value::Array(options) = value.get("method_options") else { panic!("method_options") };
        assert_eq!(*options[0].get("method"), Value::from("join_item"));
        assert_eq!(*options[0].get("api"), Value::from("test.join"));
        assert_eq!(*options[0].get("strings"), Value::Array(vec!["key".into()]));
    }

    #[test]
    fn the_js_table_carries_feeds_and_writes() {
        let value = TABLE.to_value();
        let Value::Array(fields) = value.get("fields") else { panic!("fields") };
        assert_eq!(*fields[1].get("feed"), Value::from("b"));
        assert_eq!(*fields[1].get("writable"), Value::from(true));
        assert_eq!(*fields[3].get("feed"), Value::Null);
        let Value::Array(writes) = value.get("item_writes") else { panic!("item_writes") };
        assert_eq!(*writes[0].get("list"), Value::from("items"));
        assert_eq!(*value.get("async_methods"), Value::Array(vec!["scan".into()]));
        let Value::Array(waits) = value.get("async_item_methods") else { panic!("async items") };
        assert_eq!(*waits[0].get("method"), Value::from("join_item"));
    }
}
