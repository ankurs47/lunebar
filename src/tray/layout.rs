// A dbusmenu layout (`GetLayout`'s `(ia{sv}av)`) as menu entries. Every property is optional with
// a default (visible, enabled, a standard entry); labels carry GTK mnemonics ("_Quit", "__" for an
// underscore); an icon is a theme name or PNG bytes, which are written out like a pixmap.
use std::path::Path;

use gtk::glib::{self, variant::FromVariant};

use super::MenuEntry;
use super::icon;

type Props = std::collections::HashMap<String, glib::Variant>;

/// The visible children of the layout node `node`. Blocking (icons are written to `folder`), so it
/// runs on the pool.
pub fn children(node: &glib::Variant, folder: &Path) -> Vec<MenuEntry> {
    let Some((_, _, children)) = node.get::<(i32, Props, Vec<glib::Variant>)>() else {
        return Vec::new();
    };
    children
        .iter()
        .filter_map(|child| entry(&crate::dbus::unboxed(child.clone()), folder))
        .collect()
}

/// One node as an entry; `None` when it's hidden or malformed.
fn entry(node: &glib::Variant, folder: &Path) -> Option<MenuEntry> {
    let (id, props, _) = node.get::<(i32, Props, Vec<glib::Variant>)>()?;
    let get = |name: &str| props.get(name).map(|v| crate::dbus::unboxed(v.clone()));
    if !value(&get, "visible").unwrap_or(true) {
        return None;
    }
    let children = children(node, folder);
    let toggle = match value::<String>(&get, "toggle-type").as_deref() {
        Some("checkmark") => Some("check"),
        Some("radio") => Some("radio"),
        _ => None,
    };
    let icon_data = get("icon-data").and_then(|v| v.get::<Vec<u8>>()).filter(|d| !d.is_empty());
    Some(MenuEntry {
        id,
        label: without_mnemonics(&value::<String>(&get, "label").unwrap_or_default()),
        icon: value::<String>(&get, "icon-name")
            .filter(|n| !n.is_empty())
            .or_else(|| icon::write_png_data(&icon_data?, folder)),
        enabled: value(&get, "enabled").unwrap_or(true),
        separator: value::<String>(&get, "type").as_deref() == Some("separator"),
        toggle,
        checked: toggle.is_some() && value::<i32>(&get, "toggle-state") == Some(1),
        submenu: !children.is_empty()
            || value::<String>(&get, "children-display").as_deref() == Some("submenu"),
        children,
    })
}

fn value<T: FromVariant>(get: &impl Fn(&str) -> Option<glib::Variant>, name: &str) -> Option<T> {
    get(name)?.get()
}

/// `"_Quit"` as `"Quit"`; `"__"` is a literal underscore.
pub fn without_mnemonics(label: &str) -> String {
    let mut out = String::with_capacity(label.len());
    let mut chars = label.chars().peekable();
    while let Some(c) = chars.next() {
        if c != '_' {
            out.push(c);
        } else if chars.peek() == Some(&'_') {
            out.push('_');
            chars.next();
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::TempDir;
    use glib::variant::ToVariant;

    fn node(
        id: i32,
        props: &[(&str, glib::Variant)],
        children: Vec<glib::Variant>,
    ) -> glib::Variant {
        let props: Props = props.iter().map(|(k, v)| ((*k).to_owned(), v.clone())).collect();
        let children: Vec<glib::Variant> =
            children.iter().map(glib::Variant::from_variant).collect();
        (id, props, children).to_variant()
    }

    #[test]
    fn mnemonics_are_taken_out() {
        assert_eq!(without_mnemonics("_Quit"), "Quit");
        assert_eq!(without_mnemonics("snake__case"), "snake_case");
        assert_eq!(without_mnemonics("plain"), "plain");
    }

    #[test]
    fn entries_have_defaults_and_hidden_ones_are_left_out() {
        let dir = TempDir::new();
        let root = node(
            0,
            &[("children-display", "submenu".to_variant())],
            vec![
                node(1, &[("label", "_Open".to_variant())], vec![]),
                node(2, &[("type", "separator".to_variant())], vec![]),
                node(
                    3,
                    &[("label", "Hidden".to_variant()), ("visible", false.to_variant())],
                    vec![],
                ),
                node(
                    4,
                    &[
                        ("label", "Mute".to_variant()),
                        ("toggle-type", "checkmark".to_variant()),
                        ("toggle-state", 1i32.to_variant()),
                        ("enabled", false.to_variant()),
                        ("icon-name", "audio-volume-muted".to_variant()),
                    ],
                    vec![],
                ),
                node(5, &[("label", "More".to_variant())], vec![node(6, &[], vec![])]),
                node(7, &[("children-display", "submenu".to_variant())], vec![]),
            ],
        );
        let entries = children(&root, dir.path());
        let ids: Vec<i32> = entries.iter().map(|e| e.id).collect();
        assert_eq!(ids, [1, 2, 4, 5, 7]);
        assert_eq!(entries[0], MenuEntry { id: 1, label: "Open".into(), ..MenuEntry::default() });
        assert!(entries[1].separator);
        let mute = &entries[2];
        assert_eq!((mute.toggle, mute.checked, mute.enabled), (Some("check"), true, false));
        assert_eq!(mute.icon.as_deref(), Some("audio-volume-muted"));
        assert!(entries[3].submenu && entries[3].children.len() == 1);
        assert!(entries[4].submenu && entries[4].children.is_empty(), "filled when opened");
    }

    #[test]
    fn icon_data_is_written_as_a_file() {
        let dir = TempDir::new();
        let root =
            node(0, &[], vec![node(1, &[("icon-data", vec![1u8, 2, 3].to_variant())], vec![])]);
        let icon = children(&root, dir.path()).remove(0).icon.expect("an icon file");
        assert_eq!(std::fs::read(icon).expect("written"), [1, 2, 3]);
    }
}
