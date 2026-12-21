// Validates what each built-in service publishes against its schema (`contract/services.json`,
// compiled into `Table::shapes` by `build.rs`): no undeclared fields and no missing required
// fields on top-level values, list items or live records.
use std::collections::BTreeSet;

use crate::services::core::published::Published;
use crate::services::core::table::{Kind, Shape};
use crate::value::Value;

/// Fails unless every field `published` exposes — top-level, list items and live records — matches
/// its service's schema. Every list needs at least one item so its fields are checked.
pub fn assert_schema_matches(published: &Published) {
    if let Err(message) = check_schema(published) {
        panic!("{message}");
    }
}

pub fn check_schema(published: &Published) -> Result<(), String> {
    let table = published.table();
    let values = published.values();
    let Value::Object(top) = &values else {
        return Err(format!("{}: published values are not an object", table.name));
    };
    let declared: Vec<&str> = table.fields.iter().map(|f| f.name).collect();
    check_keys(table.name, top, &declared, &[])?;

    for field in table.fields {
        match field.kind {
            Kind::List => check_list(table.name, field.name, table.shape(field.name), &values)?,
            Kind::Record => check_record(table.name, field.name, table.shape(field.name), &values)?,
            _ => {}
        }
    }
    Ok(())
}

fn check_list(
    service: &str,
    field: &str,
    shape: Option<&Shape>,
    values: &Value,
) -> Result<(), String> {
    let shape = shape.ok_or_else(|| format!("{service}.{field}: missing item shape in schema"))?;
    let Value::Array(items) = values.get(field) else {
        return Err(format!("{service}.{field}: expected a list"));
    };
    if items.is_empty() {
        return Err(format!("{service}.{field}: give it an item so its fields can be checked"));
    }
    let place = format!("{service}.{field}[]");
    for item in items {
        let Value::Object(entries) = item else {
            return Err(format!("{place}: item is not an object"));
        };
        check_keys(&place, entries, shape.required, shape.optional)?;
    }
    Ok(())
}

fn check_record(
    service: &str,
    field: &str,
    shape: Option<&Shape>,
    values: &Value,
) -> Result<(), String> {
    let shape =
        shape.ok_or_else(|| format!("{service}.{field}: missing record shape in schema"))?;
    let Value::Object(entries) = values.get(field) else {
        return Err(format!("{service}.{field}: record is not an object"));
    };
    check_keys(&format!("{service}.{field}"), entries, shape.required, shape.optional)
}

fn check_keys(
    place: &str,
    entries: &[(String, Value)],
    required: &[&str],
    optional: &[&str],
) -> Result<(), String> {
    let present: BTreeSet<&str> = entries.iter().map(|(k, _)| k.as_str()).collect();
    for key in &present {
        if !required.contains(key) && !optional.contains(key) {
            return Err(format!("{place}: published field '{key}' is not in schema"));
        }
    }
    for key in required {
        if !present.contains(key) {
            return Err(format!("{place}: missing required schema field '{key}'"));
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::services::Services;
    use crate::services::compositor::Compositor;
    use crate::services::core::schema;
    use crate::services::core::table::{Field, Table};

    static TABLE: Table = Table {
        name: "demo",
        fields: &[Field::new("items", Kind::List), Field::new("stats", Kind::Record)],
        holds: &[],
        shapes: &[
            Shape { field: "items", required: &["id", "level"], optional: &["note"] },
            Shape { field: "stats", required: &["total"], optional: &[] },
        ],
    };

    fn published(items: Value, stats: Value) -> std::rc::Rc<Published> {
        Published::ready(&TABLE, vec![items, stats])
    }

    #[test]
    fn valid_items_and_records_pass_with_or_without_optional_fields() {
        let with_opt =
            Value::object([("id", "a".into()), ("level", 1.into()), ("note", "x".into())]);
        let without_opt = Value::object([("id", "b".into()), ("level", 2.into())]);
        let stats = Value::object([("total", 10.into())]);
        let p = published(Value::Array(vec![with_opt, without_opt]), stats);
        assert_eq!(check_schema(&p), Ok(()));
    }

    #[test]
    fn extra_item_field_not_in_schema_fails() {
        let item = Value::object([("id", "a".into()), ("level", 1.into()), ("extra", true.into())]);
        let stats = Value::object([("total", 10.into())]);
        let err = check_schema(&published(Value::Array(vec![item]), stats)).unwrap_err();
        assert!(err.contains("published field 'extra' is not in schema"), "{err}");
    }

    #[test]
    fn missing_required_item_field_fails() {
        let item = Value::object([("id", "a".into())]);
        let stats = Value::object([("total", 10.into())]);
        let err = check_schema(&published(Value::Array(vec![item]), stats)).unwrap_err();
        assert!(err.contains("missing required schema field 'level'"), "{err}");
    }

    #[test]
    fn extra_record_field_not_in_schema_fails() {
        let item = Value::object([("id", "a".into()), ("level", 1.into())]);
        let stats = Value::object([("total", 10.into()), ("rogue", 0.into())]);
        let err = check_schema(&published(Value::Array(vec![item]), stats)).unwrap_err();
        assert!(err.contains("published field 'rogue' is not in schema"), "{err}");
    }

    #[test]
    fn every_schema_service_is_registered() {
        crate::testing::on_main_context(|| {
            let services = Services::new(Compositor::new("generic", |_| None));
            for table in schema::ALL {
                assert!(
                    services.get(table.name).is_some(),
                    "schema service '{}' missing",
                    table.name
                );
            }
        });
    }
}
