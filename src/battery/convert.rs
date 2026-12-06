// UPower's device properties (org.freedesktop.UPower.Device) as a `Device`: its numbered types and
// states named, and zero times and rates, which UPower uses for "unknown", as NaN.
use gtk::glib::{self, variant::FromVariant};

use super::Device;

/// The device at `id` from its properties, which `property` looks up by name; `None` while they
/// aren't known (UPower isn't running, or the device is gone).
pub fn device(id: &str, property: impl Fn(&str) -> Option<glib::Variant>) -> Option<Device> {
    let get = &property;
    let kind = get("Type")?.get::<u32>()?;
    let state = state(value(&get, "State").unwrap_or(0));
    let seconds =
        |name: &str| value::<i64>(&get, name).filter(|s| *s > 0).map_or(f64::NAN, |s| s as f64);
    let rate = value::<f64>(&get, "EnergyRate").unwrap_or(0.0);
    // A battery charging or discharging at 0 W is one whose rate UPower doesn't know.
    let moving = matches!(state, "charging" | "discharging");
    Some(Device {
        id: id.to_owned(),
        kind: kind_name(kind),
        present: value(&get, "IsPresent").unwrap_or(false),
        name: text(&get, "Model"),
        percent: value(&get, "Percentage").unwrap_or(f64::NAN),
        state,
        time_to_empty: seconds("TimeToEmpty"),
        time_to_full: seconds("TimeToFull"),
        rate: if rate == 0.0 && moving { f64::NAN } else { rate },
        icon: text(&get, "IconName"),
    })
}

fn value<T: FromVariant>(get: &impl Fn(&str) -> Option<glib::Variant>, name: &str) -> Option<T> {
    get(name)?.get()
}

fn text(get: &impl Fn(&str) -> Option<glib::Variant>, name: &str) -> Option<String> {
    value::<String>(get, name).filter(|s| !s.is_empty())
}

// UPower's `State`. Pending charge and pending discharge are both plugged in and holding.
fn state(n: u32) -> &'static str {
    match n {
        1 => "charging",
        2 => "discharging",
        3 => "empty",
        4 => "full",
        5 | 6 => "not_charging",
        _ => "unknown",
    }
}

// UPower's `Type`.
fn kind_name(n: u32) -> &'static str {
    const KINDS: [&str; 29] = [
        "unknown",
        "line_power",
        "battery",
        "ups",
        "monitor",
        "mouse",
        "keyboard",
        "pda",
        "phone",
        "media_player",
        "tablet",
        "computer",
        "gaming_input",
        "pen",
        "touchpad",
        "modem",
        "network",
        "headset",
        "speakers",
        "headphones",
        "video",
        "other_audio",
        "remote_control",
        "printer",
        "scanner",
        "camera",
        "wearable",
        "toy",
        "bluetooth_generic",
    ];
    usize::try_from(n).ok().and_then(|i| KINDS.get(i)).copied().unwrap_or("unknown")
}

#[cfg(test)]
mod tests {
    use super::*;
    use gtk::glib::variant::ToVariant;
    use std::collections::HashMap;

    fn props(entries: &[(&'static str, glib::Variant)]) -> HashMap<&'static str, glib::Variant> {
        entries.iter().cloned().collect()
    }

    fn laptop(state: u32, rate: f64) -> Option<Device> {
        let p = props(&[
            ("Type", 2u32.to_variant()),
            ("IsPresent", true.to_variant()),
            ("Percentage", 54.0f64.to_variant()),
            ("State", state.to_variant()),
            ("TimeToEmpty", 7800i64.to_variant()),
            ("TimeToFull", 0i64.to_variant()),
            ("EnergyRate", rate.to_variant()),
            ("Model", "".to_variant()),
            ("IconName", "battery-good-symbolic".to_variant()),
        ]);
        device("/bat", |name| p.get(name).cloned())
    }

    #[test]
    fn numbers_are_named_and_zeros_are_unknown() {
        let d = laptop(2, 9.5).expect("a device");
        assert_eq!((d.kind, d.state, d.present), ("battery", "discharging", true));
        assert_eq!((d.percent, d.time_to_empty, d.rate), (54.0, 7800.0, 9.5));
        assert!(d.time_to_full.is_nan());
        assert_eq!(d.name, None, "an empty model is unknown");
        assert_eq!(d.icon.as_deref(), Some("battery-good-symbolic"));
    }

    #[test]
    fn a_zero_rate_is_unknown_only_while_charging_or_discharging() {
        assert!(laptop(1, 0.0).expect("a device").rate.is_nan());
        assert_eq!(laptop(4, 0.0).expect("a device").rate, 0.0, "full draws nothing");
        assert_eq!(laptop(5, 0.0).expect("a device").state, "not_charging");
    }

    #[test]
    fn no_properties_is_no_device_and_odd_numbers_are_unknown() {
        assert_eq!(device("/x", |_| None), None);
        let p = props(&[("Type", 99u32.to_variant()), ("State", 42u32.to_variant())]);
        let d = device("/x", |name| p.get(name).cloned()).expect("a device");
        assert_eq!((d.kind, d.state), ("unknown", "unknown"));
        assert!(d.percent.is_nan());
    }
}
