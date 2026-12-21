// A service's field table (architecture.md, "Service base"): generated from `contract/services.json`
// by `build.rs`. Holds what Rust needs: the service's fields (and their kinds and feeds), its
// holds, and the declared field names of its lists' items and live records for schema tests.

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
}

impl Field {
    pub const fn new(name: &'static str, kind: Kind) -> Self {
        Self { name, kind, feed: None }
    }

    pub const fn feed(self, feed: &'static str) -> Self {
        Self { feed: Some(feed), ..self }
    }
}

/// The fields declared in the schema for a `Kind::List`'s items or a `Kind::Record`.
pub struct Shape {
    pub field: &'static str,
    pub required: &'static [&'static str],
    pub optional: &'static [&'static str],
}

pub struct Table {
    /// The service's name, `svc.<name>`, for errors.
    pub name: &'static str,
    pub fields: &'static [Field],
    /// Intents no read implies, each a feed with no fields that runs while JS holds it
    /// (`svc.brightness.hold('live')`, services.md, "Lifecycle").
    pub holds: &'static [&'static str],
    /// Declared fields for each list item and record, checked by schema tests.
    pub shapes: &'static [Shape],
}

impl Table {
    /// Nothing: a test table spells out what it has, then `..Table::NONE`.
    pub const NONE: Table = Table { name: "", fields: &[], holds: &[], shapes: &[] };

    pub fn field(&self, name: &str) -> Option<&Field> {
        self.fields.iter().find(|f| f.name == name)
    }

    pub fn shape(&self, field: &str) -> Option<&Shape> {
        self.shapes.iter().find(|s| s.field == field)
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

#[cfg(test)]
mod tests {
    use super::*;

    static TABLE: Table = Table {
        name: "test",
        fields: &[
            Field::new("available", Kind::Value).feed("a"),
            Field::new("level", Kind::Value).feed("b"),
            Field::new("items", Kind::List).feed("a"),
            Field::new("name", Kind::Constant),
        ],
        holds: &["live"],
        shapes: &[Shape { field: "items", required: &["id", "level"], optional: &["note"] }],
    };

    #[test]
    fn feeds_are_listed_once_in_order_then_holds() {
        assert_eq!(TABLE.feeds(), ["a", "b", "live"]);
    }

    #[test]
    fn shapes_look_up_by_field_name() {
        let shape = TABLE.shape("items").expect("items shape");
        assert_eq!(shape.required, ["id", "level"]);
        assert_eq!(shape.optional, ["note"]);
        assert!(TABLE.shape("missing").is_none());
    }
}
