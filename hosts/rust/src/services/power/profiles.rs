// power-profiles-daemon's properties (org.freedesktop.UPower.PowerProfiles) as the snapshot's
// profile fields: the profiles ordered from saver to performance, and no degradation as `None`.
use crate::platform::dbus::{Properties, Props};

/// The profiles power-profiles-daemon knows, from saver to performance.
pub const KNOWN_PROFILES: [&str; 3] = ["power-saver", "balanced", "performance"];

/// The profile, the profiles offered and the degradation; neutral while the properties aren't
/// known (the daemon isn't running).
pub fn read(p: impl Properties) -> (Option<String>, Vec<String>, Option<String>) {
    let profiles = p
        .value::<Vec<Props>>("Profiles")
        .map(|list| ordered(list.iter().filter_map(|p| p.value::<String>("Profile"))))
        .unwrap_or_default();
    (p.text("ActiveProfile"), profiles, p.text("PerformanceDegraded"))
}

// Known profiles from saver to performance, any others after them in the daemon's order.
fn ordered(names: impl Iterator<Item = String>) -> Vec<String> {
    let known = KNOWN_PROFILES;
    let rank = |n: &String| known.iter().position(|o| o == n).unwrap_or(known.len());
    let mut list: Vec<String> = names.collect();
    list.sort_by_key(rank);
    list
}

#[cfg(test)]
mod tests {
    use super::*;
    use gtk::glib::variant::ToVariant;

    fn profile(name: &str) -> Props {
        Props::from([
            ("Profile".to_owned(), name.to_variant()),
            ("Driver".to_owned(), "placeholder".to_variant()),
        ])
    }

    #[test]
    fn profiles_are_ordered_and_an_empty_degradation_is_none() {
        let props = Props::from([
            ("ActiveProfile".to_owned(), "balanced".to_variant()),
            (
                "Profiles".to_owned(),
                vec![profile("performance"), profile("power-saver"), profile("balanced")]
                    .to_variant(),
            ),
            ("PerformanceDegraded".to_owned(), "".to_variant()),
        ]);
        let (profile, profiles, degraded) = read(props);
        assert_eq!(profile.as_deref(), Some("balanced"));
        assert_eq!(profiles, ["power-saver", "balanced", "performance"]);
        assert_eq!(degraded, None);
    }

    #[test]
    fn nothing_known_is_neutral() {
        assert_eq!(read(Props::new()), (None, vec![], None));
    }
}
