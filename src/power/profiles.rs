// power-profiles-daemon's properties (org.freedesktop.UPower.PowerProfiles) as the snapshot's
// profile fields: the profiles ordered from saver to performance, and no degradation as `None`.
use gtk::glib;
use std::collections::HashMap;

const ORDER: [&str; 3] = ["power-saver", "balanced", "performance"];

/// The profile, the profiles offered and the degradation, from properties `property` looks up by
/// name; neutral while they aren't known (the daemon isn't running).
pub fn read(
    property: impl Fn(&str) -> Option<glib::Variant>,
) -> (Option<String>, Vec<String>, Option<String>) {
    let text = |name| property(name).and_then(|v| v.get::<String>()).filter(|s| !s.is_empty());
    let profiles = property("Profiles")
        .and_then(|v| v.get::<Vec<HashMap<String, glib::Variant>>>())
        .map(|list| ordered(list.iter().filter_map(|p| p.get("Profile")?.get::<String>())))
        .unwrap_or_default();
    (text("ActiveProfile"), profiles, text("PerformanceDegraded"))
}

// Known profiles from saver to performance, any others after them in the daemon's order.
fn ordered(names: impl Iterator<Item = String>) -> Vec<String> {
    let rank = |n: &String| ORDER.iter().position(|o| o == n).unwrap_or(ORDER.len());
    let mut list: Vec<String> = names.collect();
    list.sort_by_key(rank);
    list
}

#[cfg(test)]
mod tests {
    use super::*;
    use glib::variant::ToVariant;

    fn profile(name: &str) -> HashMap<String, glib::Variant> {
        HashMap::from([
            ("Profile".to_owned(), name.to_variant()),
            ("Driver".to_owned(), "placeholder".to_variant()),
        ])
    }

    #[test]
    fn profiles_are_ordered_and_an_empty_degradation_is_none() {
        let props = HashMap::from([
            ("ActiveProfile", "balanced".to_variant()),
            (
                "Profiles",
                vec![profile("performance"), profile("power-saver"), profile("balanced")]
                    .to_variant(),
            ),
            ("PerformanceDegraded", "".to_variant()),
        ]);
        let (profile, profiles, degraded) = read(|name| props.get(name).cloned());
        assert_eq!(profile.as_deref(), Some("balanced"));
        assert_eq!(profiles, ["power-saver", "balanced", "performance"]);
        assert_eq!(degraded, None);
    }

    #[test]
    fn nothing_known_is_neutral() {
        assert_eq!(read(|_| None), (None, vec![], None));
    }
}
