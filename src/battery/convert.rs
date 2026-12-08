// UPower's device properties (org.freedesktop.UPower.Device) as a `Device`: its numbered types and
// states named, and zero times and rates, which UPower uses for "unknown", as NaN.
use super::Device;
use crate::dbus::Properties;

/// The device at `id` from its properties; `None` while they aren't known (UPower isn't running,
/// or the device is gone).
pub fn device(id: &str, p: impl Properties) -> Option<Device> {
    let kind = p.value::<u32>("Type")?;
    let state = state(p.value("State").unwrap_or(0));
    let seconds =
        |name: &str| p.value::<i64>(name).filter(|s| *s > 0).map_or(f64::NAN, |s| s as f64);
    let rate = p.value::<f64>("EnergyRate").unwrap_or(0.0);
    // A battery charging or discharging at 0 W is one whose rate UPower doesn't know.
    let moving = matches!(state, "charging" | "discharging");
    Some(Device {
        id: id.to_owned(),
        kind: kind_name(kind),
        present: p.value("IsPresent").unwrap_or(false),
        name: p.text("Model"),
        percent: p.value("Percentage").unwrap_or(f64::NAN),
        state,
        time_to_empty: seconds("TimeToEmpty"),
        time_to_full: seconds("TimeToFull"),
        rate: if rate == 0.0 && moving { f64::NAN } else { rate },
        icon: p.text("IconName"),
    })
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
    use crate::dbus::Props;
    use gtk::glib::{self, variant::ToVariant};

    fn props(entries: &[(&str, glib::Variant)]) -> Props {
        entries.iter().map(|(name, v)| (name.to_string(), v.clone())).collect()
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
        device("/bat", p)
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
        assert_eq!(device("/x", props(&[])), None);
        let p = props(&[("Type", 99u32.to_variant()), ("State", 42u32.to_variant())]);
        let d = device("/x", p).expect("a device");
        assert_eq!((d.kind, d.state), ("unknown", "unknown"));
        assert!(d.percent.is_nan());
    }
}
