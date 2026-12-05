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
}

pub struct Field {
    pub name: &'static str,
    pub kind: Kind,
}

/// A method on a list's items, called as the service's `method` with the item's id first:
/// `workspace.focus()` is `focus_workspace(workspace.id)`.
pub struct ItemMethod {
    pub list: &'static str,
    pub name: &'static str,
    pub method: &'static str,
}

pub struct Table {
    pub fields: &'static [Field],
    /// The methods on the service object.
    pub methods: &'static [&'static str],
    pub item_methods: &'static [ItemMethod],
}

impl Table {
    /// The table as the JS wrapper reads it: `{ fields: [{ name, kind, list }], methods,
    /// item_methods: [{ list, name, method }] }`.
    pub fn to_value(&self) -> Value {
        let field = |f: &Field| {
            let (kind, list) = match f.kind {
                Kind::Constant => ("constant", Value::Null),
                Kind::Value => ("value", Value::Null),
                Kind::List => ("list", Value::Null),
                Kind::Item(list) => ("item", list.into()),
            };
            Value::object([("name", f.name.into()), ("kind", kind.into()), ("list", list)])
        };
        let item_method = |m: &ItemMethod| {
            Value::object([
                ("list", m.list.into()),
                ("name", m.name.into()),
                ("method", m.method.into()),
            ])
        };
        Value::object([
            ("fields", Value::Array(self.fields.iter().map(field).collect())),
            ("methods", Value::Array(self.methods.iter().map(|&m| m.into()).collect())),
            ("item_methods", Value::Array(self.item_methods.iter().map(item_method).collect())),
        ])
    }
}
