// A list field's change (architecture.md, "Service base"): items are plain objects matched by
// `id`, so the JS wrapper keeps one live item per id and updates only the fields that changed.
use crate::engine::Value;

/// What turns `old` into `new`: `{ add, update, remove, order }`, or `None` when they're the same.
/// `add` has whole items, `update` an item's `id` and changed fields, `remove` ids, and `order`
/// the ids in their new order, or null when the order and membership stayed.
pub fn diff(old: &[Value], new: &[Value]) -> Option<Value> {
    let id = |item: &Value| item.get("id").clone();
    let find = |list: &[Value], key: &Value| list.iter().find(|i| i.get("id") == key).cloned();
    let mut add = Vec::new();
    let mut update = Vec::new();
    for item in new {
        match find(old, item.get("id")) {
            None => add.push(item.clone()),
            Some(before) => update.extend(changed_fields(&before, item)),
        }
    }
    let remove: Vec<Value> = old.iter().map(id).filter(|key| find(new, key).is_none()).collect();
    let ids: Vec<Value> = new.iter().map(id).collect();
    let reordered = ids != old.iter().map(id).collect::<Vec<_>>();
    if add.is_empty() && update.is_empty() && !reordered {
        return None;
    }
    Some(Value::object([
        ("add", Value::Array(add)),
        ("update", Value::Array(update)),
        ("remove", Value::Array(remove)),
        ("order", if reordered { Value::Array(ids) } else { Value::Null }),
    ]))
}

// `{ id, field: value, ... }` with the fields of `after` that differ from `before`.
fn changed_fields(before: &Value, after: &Value) -> Option<Value> {
    let Value::Object(fields) = after else { return None };
    let changed: Vec<(String, Value)> =
        fields.iter().filter(|(k, v)| k != "id" && !same(before.get(k), v)).cloned().collect();
    if changed.is_empty() {
        return None;
    }
    let id = ("id".to_owned(), after.get("id").clone());
    Some(Value::Object(std::iter::once(id).chain(changed).collect()))
}

/// Equal, with NaN equal to itself at any depth: a window's `column` is NaN outside a scrolling
/// layout, and a temperature is NaN without a sensor.
pub fn same(a: &Value, b: &Value) -> bool {
    match (a, b) {
        (Value::Float(x), Value::Float(y)) => x == y || (x.is_nan() && y.is_nan()),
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
        Value::object([("id", id.into()), ("name", name.into()), ("n", Value::Float(f64::NAN))])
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
    fn nan_is_the_same_at_any_depth() {
        let nested = |v: f64| Value::object([("a", Value::Array(vec![Value::Float(v)]))]);
        assert!(same(&nested(f64::NAN), &nested(f64::NAN)));
        assert!(!same(&nested(f64::NAN), &nested(1.0)));
        assert!(!same(&Value::Array(vec![]), &Value::Array(vec![Value::Null])));
        assert!(same(&Value::Int(50), &Value::Float(50.0)));
        assert!(!same(&Value::Int(50), &Value::Float(50.5)));
    }

    #[test]
    fn a_move_is_an_order() {
        let change = diff(&[item("1", "a"), item("2", "b")], &[item("2", "b"), item("1", "a")]);
        assert_eq!(*change.expect("a change").get("order"), ids(&["2", "1"]));
    }
}
