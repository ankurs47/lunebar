// The display's monitors as the fields bars match on (config.md, "Matching outputs").
use gtk::gdk;
use gtk::prelude::*;

use crate::engine::Value;

fn monitors() -> Vec<gdk::Monitor> {
    let Some(display) = gdk::Display::default() else { return Vec::new() };
    let list = display.monitors();
    (0..list.n_items()).filter_map(|i| list.item(i).and_downcast::<gdk::Monitor>()).collect()
}

fn fields(m: &gdk::Monitor) -> Value {
    let text =
        |s: Option<gtk::glib::GString>| Value::from(s.map(|s| s.to_string()).unwrap_or_default());
    Value::object([
        ("connector", text(m.connector())),
        ("make", text(m.manufacturer())),
        ("model", text(m.model())),
        ("description", text(m.description())),
    ])
}

/// Every connected output's `{ connector, make, model, description }`; unknown fields are "". A
/// monitor whose connector isn't known yet is left out until it is.
pub fn describe_all() -> Vec<Value> {
    monitors().iter().filter(|m| m.connector().is_some()).map(fields).collect()
}

/// The fields of the output named `connector`, or just its connector when it's gone.
pub fn describe(connector: &str) -> Value {
    let found = monitors().into_iter().find(|m| m.connector().as_deref() == Some(connector));
    found.map_or_else(|| Value::object([("connector", connector.into())]), |m| fields(&m))
}

pub fn monitor(connector: &str) -> Option<gdk::Monitor> {
    monitors().into_iter().find(|m| m.connector().as_deref() == Some(connector))
}

/// "DP-3 (Dell Inc. DELL U2723QE)", for logs.
pub fn label(output: &Value) -> String {
    let get = |k: &str| output.get(k).as_str().unwrap_or_default().to_owned();
    let name = format!("{} {}", get("make"), get("model")).trim().to_owned();
    if name.is_empty() { get("connector") } else { format!("{} ({name})", get("connector")) }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn labels_name_the_monitor_when_known() {
        let full = Value::object([
            ("connector", "DP-3".into()),
            ("make", "Dell Inc.".into()),
            ("model", "U2723QE".into()),
        ]);
        assert_eq!(label(&full), "DP-3 (Dell Inc. U2723QE)");
        assert_eq!(label(&Value::object([("connector", "HEADLESS-1".into())])), "HEADLESS-1");
    }
}
