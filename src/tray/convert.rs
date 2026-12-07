// A StatusNotifierItem's properties as an `Item` (the icon aside, which icon.rs resolves). Apps fill
// them loosely: empty strings for "none", a menu path of "/" or "/NO_DBUSMENU" for no menu, a status
// in any case, a tooltip whose description is HTML-ish.
use gtk::glib::{self, variant::FromVariant};

use super::Item;
use super::icon::{Pixmap, Source};

/// Looks a property up by name; `None` when the item doesn't have it.
pub trait Properties {
    fn get(&self, name: &str) -> Option<glib::Variant>;

    fn value<T: FromVariant>(&self, name: &str) -> Option<T> {
        self.get(name)?.get()
    }

    /// A string property, `None` when missing or empty.
    fn text(&self, name: &str) -> Option<String> {
        self.value::<String>(name).filter(|s| !s.is_empty())
    }
}

impl<F: Fn(&str) -> Option<glib::Variant>> Properties for F {
    fn get(&self, name: &str) -> Option<glib::Variant> {
        self(name)
    }
}

/// The item `id` from its properties, with its icon already resolved.
pub fn item(id: &str, p: &impl Properties, icon: Option<String>) -> Item {
    Item {
        id: id.to_owned(),
        sni_id: p.text("Id"),
        title: p.text("Title").or_else(|| p.text("Id")),
        icon,
        status: status(p.text("Status").as_deref()),
        tooltip: p.get("ToolTip").and_then(|t| tooltip(&t)),
        has_menu: menu_path(p).is_some(),
        menu_only: p.value("ItemIsMenu").unwrap_or(false),
    }
}

/// The item's dbusmenu object, if it has one.
pub fn menu_path(p: &impl Properties) -> Option<String> {
    let path = p.value::<glib::variant::ObjectPath>("Menu").map(|o| o.as_str().to_owned());
    // Some apps send the path as a plain string.
    let path = path.or_else(|| p.text("Menu"))?;
    (!matches!(path.as_str(), "" | "/" | "/NO_DBUSMENU")).then_some(path)
}

/// SNI's `Status` (`Active`, `Passive`, `NeedsAttention`); an unknown or missing one is active.
pub fn status(s: Option<&str>) -> &'static str {
    match s.map(str::to_ascii_lowercase).as_deref() {
        Some("passive") => "passive",
        Some("needsattention") => "attention",
        _ => "active",
    }
}

/// Where the icon comes from: the attention icon while the item needs attention, if it has one.
pub fn icon_source(p: &impl Properties) -> Source {
    let attention = status(p.text("Status").as_deref()) == "attention";
    let pixmaps = |name: &str| p.get(name).map(|v| pixmaps(&v)).unwrap_or_default();
    let (name, pixmaps) = match (p.text("AttentionIconName"), pixmaps("AttentionIconPixmap")) {
        (name, pixmaps) if attention && (name.is_some() || !pixmaps.is_empty()) => (name, pixmaps),
        _ => (p.text("IconName"), pixmaps("IconPixmap")),
    };
    Source { name, theme_path: p.text("IconThemePath"), pixmaps }
}

/// SNI's `a(iiay)`: ARGB32 images, big-endian, of any sizes; malformed ones are left out.
pub fn pixmaps(v: &glib::Variant) -> Vec<Pixmap> {
    let Some(list) = v.get::<Vec<(i32, i32, Vec<u8>)>>() else { return Vec::new() };
    list.into_iter()
        .filter_map(|(w, h, data)| {
            let (w, h) = (u32::try_from(w).ok()?, u32::try_from(h).ok()?);
            let size = (w as usize).checked_mul(h as usize).and_then(|n| n.checked_mul(4));
            (w > 0 && h > 0 && size == Some(data.len())).then_some(Pixmap {
                width: w,
                height: h,
                argb: data,
            })
        })
        .collect()
}

/// SNI's `ToolTip`, `(icon name, pixmaps, title, description)`, as plain text: the title, then the
/// description without its markup.
pub fn tooltip(v: &glib::Variant) -> Option<String> {
    let (_, _, title, description) =
        v.get::<(String, Vec<(i32, i32, Vec<u8>)>, String, String)>()?;
    // Qt apps put markup and entities in the title too.
    let (title, description) = (plain_text(&title), plain_text(&description));
    let parts: Vec<&str> =
        [title.trim(), description.trim()].into_iter().filter(|s| !s.is_empty()).collect();
    match parts.as_slice() {
        [] => None,
        [a, b] if a == b => Some((*a).to_owned()),
        _ => Some(parts.join("\n")),
    }
}

/// `text` with its tags taken out (`<br>` as a line break) and its entities decoded.
fn plain_text(text: &str) -> String {
    let mut out = String::new();
    let mut rest = text;
    while let Some(start) = rest.find('<') {
        out.push_str(&rest[..start]);
        let Some(end) = rest[start..].find('>') else {
            rest = &rest[start..];
            break;
        };
        let tag = rest[start + 1..start + end].trim().to_ascii_lowercase();
        if tag.starts_with("br") {
            out.push('\n');
        }
        rest = &rest[start + end + 1..];
    }
    out.push_str(rest);
    html_escape::decode_html_entities(&out).into_owned()
}

#[cfg(test)]
mod tests {
    use super::*;
    use glib::variant::ToVariant;
    use std::collections::HashMap;

    fn props(entries: &[(&str, glib::Variant)]) -> impl Properties + use<> {
        let map: HashMap<String, glib::Variant> =
            entries.iter().map(|(k, v)| ((*k).to_owned(), v.clone())).collect();
        move |name: &str| map.get(name).cloned()
    }

    fn path(p: &str) -> glib::Variant {
        glib::variant::ObjectPath::try_from(p).expect("a path").to_variant()
    }

    #[test]
    fn the_title_falls_back_to_the_id_and_empty_strings_are_none() {
        let p = props(&[("Title", "".to_variant()), ("Id", "steam".to_variant())]);
        let item = item("x", &p, None);
        assert_eq!(item.title.as_deref(), Some("steam"));
        assert_eq!(item.sni_id.as_deref(), Some("steam"));
        assert_eq!(item.status, "active");
        assert!(!item.has_menu && !item.menu_only);
    }

    #[test]
    fn menu_paths_that_mean_none_are_no_menu() {
        for none in ["/", "/NO_DBUSMENU"] {
            assert_eq!(menu_path(&props(&[("Menu", path(none))])), None);
        }
        assert_eq!(menu_path(&props(&[("Menu", path("/MenuBar"))])).as_deref(), Some("/MenuBar"));
        assert_eq!(menu_path(&props(&[("Menu", "/m".to_variant())])).as_deref(), Some("/m"));
    }

    #[test]
    fn statuses_are_named_in_any_case() {
        assert_eq!(status(Some("NeedsAttention")), "attention");
        assert_eq!(status(Some("passive")), "passive");
        assert_eq!(status(Some("weird")), "active");
        assert_eq!(status(None), "active");
    }

    #[test]
    fn the_attention_icon_is_used_only_while_needed_and_present() {
        let base = [
            ("IconName", "app".to_variant()),
            ("AttentionIconName", "app-alert".to_variant()),
            ("IconThemePath", "/opt/app/icons".to_variant()),
        ];
        assert_eq!(icon_source(&props(&base)).name.as_deref(), Some("app"));
        let mut needs = base.to_vec();
        needs.push(("Status", "NeedsAttention".to_variant()));
        let source = icon_source(&props(&needs));
        assert_eq!(source.name.as_deref(), Some("app-alert"));
        assert_eq!(source.theme_path.as_deref(), Some("/opt/app/icons"));
        let plain = props(&[("IconName", "app".to_variant()), needs[3].clone()]);
        assert_eq!(icon_source(&plain).name.as_deref(), Some("app"), "no attention icon");
    }

    #[test]
    fn malformed_pixmaps_are_left_out() {
        let list = vec![(2i32, 2i32, vec![0u8; 16]), (2, 2, vec![0u8; 3]), (-1, 1, vec![])];
        let found = pixmaps(&list.to_variant());
        assert_eq!(found.len(), 1);
        assert_eq!((found[0].width, found[0].height), (2, 2));
    }

    #[test]
    fn tooltips_are_plain_text() {
        let tip = |title: &str, description: &str| {
            let v = ("", Vec::<(i32, i32, Vec<u8>)>::new(), title, description).to_variant();
            tooltip(&v)
        };
        assert_eq!(tip("Discord", "").as_deref(), Some("Discord"));
        assert_eq!(tip("", "").as_deref(), None);
        assert_eq!(
            tip("Mail", "<b>3</b> unread<br/>a &amp; b").as_deref(),
            Some("Mail\n3 unread\na & b")
        );
        assert_eq!(tip("Same", "Same").as_deref(), Some("Same"));
        assert_eq!(tip("<b>Tom&apos;s</b>", "").as_deref(), Some("Tom's"));
        let huge = vec![(i32::MAX, i32::MAX, vec![0u8; 4])];
        assert!(pixmaps(&huge.to_variant()).is_empty(), "no overflow");
    }

    #[test]
    fn named_and_numeric_entities_are_decoded() {
        assert_eq!(plain_text("a&nbsp;&mdash;&#8212;&#x2014;b"), "a\u{a0}———b");
        assert_eq!(plain_text("&lt;br&gt; &amp;amp;"), "<br> &amp;", "decoded once, after tags");
    }
}
