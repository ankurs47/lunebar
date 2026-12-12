// The capability set (capabilities.md): what the running backend can provide, fixed once it has
// started, and handed to JS as `bar.caps`.
use crate::engine::Value;

/// One capability, named after the feature, not the protocol.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Cap {
    Workspaces,
    Windows,
    WindowWorkspaces,
    MoveWindows,
    Urgent,
    Fullscreen,
    Columns,
    KeyboardLayout,
    Modes,
    Overview,
    PowerOffMonitors,
    Quit,
    Blur,
    PopupKeys,
    EntryKeys,
    WindowCapture,
    StayAwake,
}

impl Cap {
    pub const ALL: [Cap; 17] = [
        Cap::Workspaces,
        Cap::Windows,
        Cap::WindowWorkspaces,
        Cap::MoveWindows,
        Cap::Urgent,
        Cap::Fullscreen,
        Cap::Columns,
        Cap::KeyboardLayout,
        Cap::Modes,
        Cap::Overview,
        Cap::PowerOffMonitors,
        Cap::Quit,
        Cap::Blur,
        Cap::PopupKeys,
        Cap::EntryKeys,
        Cap::WindowCapture,
        Cap::StayAwake,
    ];

    /// The name `bar.caps` uses.
    pub fn name(self) -> &'static str {
        match self {
            Cap::Workspaces => "workspaces",
            Cap::Windows => "windows",
            Cap::WindowWorkspaces => "window_workspaces",
            Cap::MoveWindows => "move_windows",
            Cap::Urgent => "urgent",
            Cap::Fullscreen => "fullscreen",
            Cap::Columns => "columns",
            Cap::KeyboardLayout => "keyboard_layout",
            Cap::Modes => "modes",
            Cap::Overview => "overview",
            Cap::PowerOffMonitors => "power_off_monitors",
            Cap::Quit => "quit",
            Cap::Blur => "blur",
            Cap::PopupKeys => "popup_keys",
            Cap::EntryKeys => "entry_keys",
            Cap::WindowCapture => "window_capture",
            Cap::StayAwake => "stay_awake",
        }
    }

    pub fn from_name(name: &str) -> Option<Cap> {
        Cap::ALL.into_iter().find(|c| c.name() == name)
    }

    fn bit(self) -> u32 {
        1 << self as u32
    }
}

/// A set of capabilities.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Caps(u32);

impl Caps {
    pub fn of(caps: &[Cap]) -> Self {
        Self(caps.iter().fold(0, |bits, c| bits | c.bit()))
    }

    pub fn has(self, cap: Cap) -> bool {
        self.0 & cap.bit() != 0
    }

    pub fn with(self, cap: Cap) -> Self {
        Self(self.0 | cap.bit())
    }

    pub fn without(self, cap: Cap) -> Self {
        Self(self.0 & !cap.bit())
    }

    /// The capabilities not in the set, in the table's order.
    pub fn missing(self) -> Vec<Cap> {
        Cap::ALL.into_iter().filter(|&c| !self.has(c)).collect()
    }

    /// Every capability by name, `true` or `false`: what `bar.caps` is made from.
    pub fn to_value(self) -> Value {
        Value::Object(Cap::ALL.iter().map(|&c| (c.name().to_owned(), self.has(c).into())).collect())
    }

    /// The set with `LUNEBAR_CAPS` applied: a comma-separated list of `-name`, each turning a
    /// capability off. It can only remove; anything else is a problem, returned to be logged.
    pub fn restricted_by(self, spec: &str) -> (Self, Vec<String>) {
        let mut problems = Vec::new();
        let caps =
            spec.split(',').map(str::trim).filter(|s| !s.is_empty()).fold(self, |caps, item| {
                match item.strip_prefix('-').map(|name| (name, Cap::from_name(name))) {
                    Some((_, Some(cap))) => caps.without(cap),
                    Some((name, None)) => {
                        problems.push(format!("LUNEBAR_CAPS: unknown capability {name}"));
                        caps
                    }
                    None => {
                        problems.push(format!(
                            "LUNEBAR_CAPS: {item}: capabilities can only be removed (-{item})"
                        ));
                        caps
                    }
                }
            });
        (caps, problems)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_name_maps_back_to_its_cap() {
        for cap in Cap::ALL {
            assert_eq!(Cap::from_name(cap.name()), Some(cap));
        }
        assert_eq!(Cap::from_name("window"), None);
    }

    #[test]
    fn missing_lists_the_rest_in_order() {
        let caps = Caps::of(&Cap::ALL[2..]);
        assert_eq!(caps.missing(), vec![Cap::Workspaces, Cap::Windows]);
        assert!(Caps::of(&Cap::ALL).missing().is_empty());
    }

    #[test]
    fn value_names_every_cap() {
        let value = Caps::of(&[Cap::Blur]).to_value();
        assert_eq!(value.get("blur").as_bool(), Some(true));
        assert_eq!(value.get("windows").as_bool(), Some(false));
        let Value::Object(fields) = value else { panic!("an object") };
        assert_eq!(fields.len(), Cap::ALL.len());
    }

    #[test]
    fn lunebar_caps_only_removes() {
        let caps = Caps::of(&[Cap::Workspaces, Cap::Windows]);
        let (restricted, problems) = caps.restricted_by("-windows, -blur,");
        assert_eq!(restricted, Caps::of(&[Cap::Workspaces]));
        assert!(problems.is_empty());
        let (same, problems) = caps.restricted_by("overview,-window");
        assert_eq!(same, caps);
        assert_eq!(problems.len(), 2);
        assert!(problems[0].contains("only be removed"), "{problems:?}");
        assert!(problems[1].contains("unknown capability window"), "{problems:?}");
    }
}
