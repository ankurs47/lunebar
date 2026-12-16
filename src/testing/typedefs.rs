// The service typedefs of js/lunebar/svc.js, held to what each service publishes (#95): a
// service's properties are its table's fields and methods, an item's are the fields its list
// publishes and its item methods, and a record's its keys. The names can't drift; the value types
// are kept by hand.
use std::collections::{BTreeSet, HashMap};

use crate::engine::Value;
use crate::services::Published;
use crate::services::table::{Kind, Table};

const SVC_JS: &str = include_str!("../../js/lunebar/svc.js");

/// A typedef's properties: their types by name.
type Properties = HashMap<String, String>;

/// Fails unless the typedefs of `published`'s service, and of its lists' items, name exactly what
/// it publishes. Every list needs an item, so its fields are known.
pub fn assert_typedefs_match(published: &Published) {
    let typedefs = typedefs();
    let table = published.table();
    let service = typedef(&typedefs, &service_typedef(table.name));
    assert_eq!(names(service), service_names(table), "{}'s typedef", table.name);
    let values = published.values();
    for field in table.fields.iter().filter(|f| f.kind == Kind::List) {
        let item = item_typedef(&service[field.name]);
        let published = item_names(table, field.name, first_item(&values, field.name));
        assert_eq!(names(typedef(&typedefs, &item)), published, "{item}'s typedef");
    }
    for field in table.fields.iter().filter(|f| f.kind == Kind::Record) {
        let record = &service[field.name];
        let Value::Object(keys) = values.get(field.name) else { panic!("a record is an object") };
        let published = keys.iter().map(|(k, _)| k.clone()).collect();
        assert_eq!(names(typedef(&typedefs, record)), published, "{record}'s typedef");
    }
}

fn typedef<'a>(typedefs: &'a HashMap<String, Properties>, name: &str) -> &'a Properties {
    typedefs.get(name).unwrap_or_else(|| panic!("svc.js has no typedef {name}"))
}

/// `audio` → `AudioService`.
fn service_typedef(name: &str) -> String {
    let mut chars = name.chars();
    let first = chars.next().map(|c| c.to_ascii_uppercase()).into_iter();
    first.chain(chars).chain("Service".chars()).collect()
}

/// `Signal<AudioDevice[]>` → `AudioDevice`.
fn item_typedef(list_type: &str) -> String {
    let inner = list_type.strip_prefix("Signal<").and_then(|t| t.strip_suffix("[]>"));
    inner.unwrap_or_else(|| panic!("a list's type is Signal<Item[]>, not {list_type}")).into()
}

fn names(properties: &Properties) -> BTreeSet<String> {
    properties.keys().cloned().collect()
}

fn service_names(table: &Table) -> BTreeSet<String> {
    let fields = table.fields.iter().map(|f| f.name);
    let methods = table.methods.iter().chain(table.async_methods).copied();
    let hold = (!table.holds.is_empty()).then_some("hold");
    fields.chain(methods).chain(hold).map(String::from).collect()
}

fn item_names(table: &Table, list: &str, item: &Value) -> BTreeSet<String> {
    let Value::Object(fields) = item else { panic!("{list}'s items are objects") };
    let methods = table.item_methods.iter().chain(table.async_item_methods);
    let methods = methods.filter(|m| m.list == list).map(|m| m.name.to_string());
    fields.iter().map(|(name, _)| name.clone()).chain(methods).collect()
}

fn first_item<'a>(values: &'a Value, list: &str) -> &'a Value {
    match values.get(list) {
        Value::Array(items) if !items.is_empty() => &items[0],
        _ => panic!("give {list} an item, so its fields can be checked"),
    }
}

/// Every typedef in svc.js with its properties, from the text of its doc comments.
fn typedefs() -> HashMap<String, Properties> {
    let mut all: Vec<(String, Properties)> = Vec::new();
    for (tag, ty, name) in tags(&doc_text()) {
        match (tag, all.last_mut()) {
            ("typedef", _) => all.push((name, Properties::new())),
            ("property", Some((_, properties))) => {
                properties.insert(name, ty);
            }
            _ => {}
        }
    }
    all.into_iter().collect()
}

/// The doc comments' text, one line, without the comment marks.
fn doc_text() -> String {
    let mut text = String::new();
    let mut inside = false;
    for line in SVC_JS.lines().map(str::trim) {
        inside |= line.starts_with("/**");
        if inside {
            let line = line.trim_start_matches("/**").trim_end_matches("*/");
            text.push(' ');
            text.push_str(line.trim_start_matches('*'));
        }
        inside &= !line.ends_with("*/");
    }
    text
}

/// Each `@tag {type} name` of `text`; a tag without a type gives an empty one.
fn tags(text: &str) -> Vec<(&str, String, String)> {
    text.split(" @").skip(1).map(tag).collect()
}

/// `property {Signal<string>} [short_name] its nickname` → `property`, its type and name.
fn tag(chunk: &str) -> (&str, String, String) {
    let (tag, rest) = chunk.split_once(char::is_whitespace).unwrap_or((chunk, ""));
    let (ty, rest) = braced(rest.trim_start());
    let name = rest.split_whitespace().next().unwrap_or("");
    let name = name.trim_start_matches('[').split(['=', ']']).next().unwrap_or("");
    (tag, ty.to_string(), name.to_string())
}

/// The `{...}` that `text` starts with, without its braces, and what follows it.
fn braced(text: &str) -> (&str, &str) {
    if !text.starts_with('{') {
        return ("", text);
    }
    let mut depth = 0;
    for (i, c) in text.char_indices() {
        depth += match c {
            '{' => 1,
            '}' => -1,
            _ => 0,
        };
        if depth == 0 {
            return (&text[1..i], &text[i + 1..]);
        }
    }
    panic!("an unclosed type in svc.js: {text}")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn typedefs_are_read_with_their_properties_and_types() {
        let all = typedefs();
        let workspace = &all["Workspace"];
        assert_eq!(workspace["index"], "Signal<number>");
        assert_eq!(workspace["focus"], "() => void");
        let device = &all["AudioDevice"];
        assert!(device.contains_key("short_name"), "an optional property");
        assert!(all["PowerService"]["can"].contains("power_off: boolean"), "a type over lines");
    }

    #[test]
    fn names_map_to_typedefs() {
        assert_eq!(service_typedef("audio"), "AudioService");
        assert_eq!(item_typedef("Signal<AudioDevice[]>"), "AudioDevice");
    }
}
