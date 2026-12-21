// A list field's change (architecture.md, "Service base"): items are plain objects matched by
// `id`, so the JS wrapper keeps one live item per id and updates only the fields that changed.
use std::collections::HashMap;

use crate::engine::Value;

/// Lists at most this long are searched in order; a map costs more than it saves.
const INDEX_ABOVE: usize = 8;

/// What turns `old` into `new`: `{ add, update, remove, order }`, or `None` when they're the same.
/// `add` has whole items, `update` an item's `id` and changed fields, `remove` ids, and `order`
/// the ids in their new order, or null when the order and membership stayed.
pub fn diff(old: &[Value], new: &[Value]) -> Option<Value> {
    let (in_old, in_new) = (Items::new(old), Items::new(new));
    let mut add = Vec::new();
    let mut update = Vec::new();
    for item in new {
        match in_old.find(item.get("id")) {
            None => add.push(item.clone()),
            Some(before) => update.extend(changed_fields(before, item)),
        }
    }
    let remove: Vec<Value> = old
        .iter()
        .map(|item| item.get("id"))
        .filter(|key| in_new.find(key).is_none())
        .cloned()
        .collect();
    let reordered =
        new.len() != old.len() || new.iter().zip(old).any(|(a, b)| a.get("id") != b.get("id"));
    if add.is_empty() && update.is_empty() && !reordered {
        return None;
    }
    let ids = || Value::Array(new.iter().map(|item| item.get("id").clone()).collect());
    Some(Value::object([
        ("add", Value::Array(add)),
        ("update", Value::Array(update)),
        ("remove", Value::Array(remove)),
        ("order", if reordered { ids() } else { Value::Null }),
    ]))
}

/// An `id` that can key a map: ids are strings or whole numbers.
#[derive(Clone, Copy, PartialEq, Eq, Hash)]
enum Key<'a> {
    Text(&'a str),
    Number(i64),
}

impl<'a> Key<'a> {
    fn of(id: &'a Value) -> Option<Self> {
        match id {
            Value::String(s) => Some(Key::Text(s)),
            Value::Int(n) => Some(Key::Number(*n)),
            _ => None,
        }
    }
}

/// A list's items by `id`: searched in order when short or when some id is neither a string nor
/// a whole number, from a map otherwise. The first of equal ids wins either way.
struct Items<'a> {
    list: &'a [Value],
    index: Option<HashMap<Key<'a>, &'a Value>>,
}

impl<'a> Items<'a> {
    fn new(list: &'a [Value]) -> Self {
        let index = (list.len() > INDEX_ABOVE).then(|| Self::index(list)).flatten();
        Self { list, index }
    }

    fn index(list: &'a [Value]) -> Option<HashMap<Key<'a>, &'a Value>> {
        let mut index = HashMap::with_capacity(list.len());
        for item in list {
            index.entry(Key::of(item.get("id"))?).or_insert(item);
        }
        Some(index)
    }

    fn find(&self, id: &Value) -> Option<&'a Value> {
        match &self.index {
            Some(index) => index.get(&Key::of(id)?).copied(),
            None => self.list.iter().find(|i| i.get("id") == id),
        }
    }
}

// `{ id, field: value, ... }` with the fields of `after` that differ from `before`.
fn changed_fields(before: &Value, after: &Value) -> Option<Value> {
    let Value::Object(fields) = after else { return None };
    let differs = |k: &str, v: &Value, was: &Value| k != "id" && !same(was, v);
    let changed: Vec<(String, Value)> = match before {
        // The usual case: the same keys in the same order, so no lookups.
        Value::Object(was)
            if was.len() == fields.len() && was.iter().zip(fields).all(|(a, b)| a.0 == b.0) =>
        {
            fields
                .iter()
                .zip(was)
                .filter(|((k, v), (_, w))| differs(k, v, w))
                .map(|(f, _)| f.clone())
                .collect()
        }
        _ => fields.iter().filter(|(k, v)| differs(k, v, before.get(k))).cloned().collect(),
    };
    if changed.is_empty() {
        return None;
    }
    let id = ("id".to_owned(), after.get("id").clone());
    Some(Value::Object(std::iter::once(id).chain(changed).collect()))
}

/// Equal at any depth, with a whole float equal to the same integer.
pub fn same(a: &Value, b: &Value) -> bool {
    match (a, b) {
        // JS sends whole numbers as integers: 50 from a slider is the level 50.0.
        (Value::Int(i), Value::Float(f)) | (Value::Float(f), Value::Int(i)) => *i as f64 == *f,
        (Value::Array(x), Value::Array(y)) => {
            x.len() == y.len() && x.iter().zip(y).all(|(a, b)| same(a, b))
        }
        (Value::Object(x), Value::Object(y)) => {
            x.len() == y.len() && x.iter().zip(y).all(|((ka, a), (kb, b))| ka == kb && same(a, b))
        }
        _ => a == b,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn item(id: &str, name: &str) -> Value {
        Value::object([("id", id.into()), ("name", name.into()), ("n", Value::Float(0.5))])
    }

    fn ids(values: &[&str]) -> Value {
        Value::Array(values.iter().map(|&v| v.into()).collect())
    }

    #[test]
    fn equal_lists_have_no_change() {
        assert_eq!(diff(&[item("1", "a")], &[item("1", "a")]), None);
        assert_eq!(diff(&[], &[]), None);
    }

    #[test]
    fn a_changed_item_sends_only_its_changed_fields() {
        let change = diff(&[item("1", "a"), item("2", "b")], &[item("1", "a"), item("2", "c")]);
        let change = change.expect("a change");
        assert_eq!(
            *change.get("update"),
            Value::Array(vec![Value::object([("id", "2".into()), ("name", "c".into())])])
        );
        assert_eq!(*change.get("order"), Value::Null);
        assert_eq!(*change.get("add"), Value::Array(vec![]));
    }

    #[test]
    fn added_and_removed_items_come_with_the_order() {
        let change = diff(&[item("1", "a"), item("2", "b")], &[item("3", "c"), item("1", "a")]);
        let change = change.expect("a change");
        assert!(same(change.get("add"), &Value::Array(vec![item("3", "c")])));
        assert_eq!(*change.get("remove"), ids(&["2"]));
        assert_eq!(*change.get("order"), ids(&["3", "1"]));
    }

    #[test]
    fn values_compare_at_any_depth() {
        let nested = |v: f64| Value::object([("a", Value::Array(vec![Value::Float(v)]))]);
        assert!(same(&nested(1.0), &nested(1.0)));
        assert!(!same(&nested(0.5), &nested(1.0)));
        assert!(!same(&Value::Array(vec![]), &Value::Array(vec![Value::Null])));
        assert!(same(&Value::Int(50), &Value::Float(50.0)));
        assert!(!same(&Value::Int(50), &Value::Float(50.5)));
    }

    #[test]
    fn long_lists_match_by_id_the_same_way() {
        let list = |name: &str| -> Vec<Value> {
            (0..20).map(|i| item(&i.to_string(), if i == 13 { name } else { "x" })).collect()
        };
        let change = diff(&list("a"), &list("b")).expect("a change");
        assert_eq!(
            *change.get("update"),
            Value::Array(vec![Value::object([("id", "13".into()), ("name", "b".into())])])
        );
        assert_eq!(*change.get("order"), Value::Null);
        let mut shorter = list("a");
        shorter.remove(3);
        let change = diff(&list("a"), &shorter).expect("a change");
        assert_eq!(*change.get("remove"), ids(&["3"]));
    }

    #[test]
    fn long_lists_with_numeric_ids_and_repeated_ids_match_like_short_ones() {
        let numbered = |n: i64| Value::object([("id", Value::Int(n)), ("v", Value::Int(n))]);
        let list: Vec<Value> = (0..20).map(numbered).collect();
        let items = Items::new(&list);
        assert!(items.index.is_some());
        assert_eq!(items.find(&Value::Int(7)), Some(&list[7]));
        assert_eq!(items.find(&Value::Int(99)), None);
        assert_eq!(items.find(&"7".into()), None);
        let mut repeated = list.clone();
        repeated.push(Value::object([("id", Value::Int(7)), ("v", Value::Int(-1))]));
        assert_eq!(Items::new(&repeated).find(&Value::Int(7)), Some(&list[7]), "the first wins");
    }

    #[test]
    fn fields_in_another_order_still_compare_by_name() {
        let before = Value::object([("id", "1".into()), ("a", 1.into()), ("b", 2.into())]);
        let after = Value::object([("id", "1".into()), ("b", 3.into()), ("a", 1.into())]);
        let change = diff(&[before], &[after]).expect("a change");
        assert_eq!(
            *change.get("update"),
            Value::Array(vec![Value::object([("id", "1".into()), ("b", 3.into())])])
        );
    }

    #[test]
    fn a_move_is_an_order() {
        let change = diff(&[item("1", "a"), item("2", "b")], &[item("2", "b"), item("1", "a")]);
        assert_eq!(*change.expect("a change").get("order"), ids(&["2", "1"]));
    }
}
