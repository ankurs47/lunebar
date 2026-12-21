// The capability set (capabilities.md): what the running backend can provide, fixed once it has
// started, and handed to JS as `bar.caps`.
use crate::platform::wayland::Globals;
use crate::value::Value;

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

/// What the compositor's Wayland globals give whatever the backend: blur, window capture and idle
/// inhibit. Probed once, for every backend.
pub fn from_wayland_globals(globals: &Globals) -> Caps {
    let capture = globals.has("ext_image_copy_capture_manager_v1")
        && globals.has("ext_foreign_toplevel_image_capture_source_manager_v1");
    let pairs = [
        (Cap::Blur, globals.has("ext_background_effect_manager_v1")),
        (Cap::WindowCapture, capture),
        (Cap::StayAwake, globals.has("zwp_idle_inhibit_manager_v1")),
    ];
    pairs.into_iter().filter(|(_, has)| *has).fold(Caps::default(), |caps, (c, _)| caps.with(c))
}

/// The capabilities that hold: the started backend's `own` and what the globals give, less
/// `restrictions` (`LUNEBAR_CAPS`); none if no backend started. Problems in `restrictions` come
/// back to be logged.
pub fn available(own: Option<Caps>, globals: &Globals, restrictions: &str) -> (Caps, Vec<String>) {
    let caps = own.map(|own| own.union(from_wayland_globals(globals))).unwrap_or_default();
    caps.restricted_by(restrictions)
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

    pub fn union(self, other: Caps) -> Self {
        Self(self.0 | other.0)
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

    fn globals(interfaces: &[&str]) -> Globals {
        let global = |(name, interface): (u32, &&str)| crate::platform::wayland::Global {
            name,
            interface: (*interface).to_owned(),
            version: 1,
        };
        Globals(interfaces.iter().zip(1..).map(|(i, n)| global((n, i))).collect())
    }

    #[test]
    fn the_globals_give_blur_capture_and_stay_awake() {
        assert_eq!(from_wayland_globals(&globals(&["wl_compositor"])), Caps::default());
        let all = from_wayland_globals(&globals(&[
            "ext_background_effect_manager_v1",
            "ext_image_copy_capture_manager_v1",
            "ext_foreign_toplevel_image_capture_source_manager_v1",
            "zwp_idle_inhibit_manager_v1",
        ]));
        assert_eq!(all, Caps::of(&[Cap::Blur, Cap::WindowCapture, Cap::StayAwake]));
        // Capture needs both globals.
        let half = from_wayland_globals(&globals(&["ext_image_copy_capture_manager_v1"]));
        assert!(!half.has(Cap::WindowCapture));
    }

    #[test]
    fn available_is_the_backends_and_the_globals_less_the_restrictions() {
        let present = globals(&["ext_background_effect_manager_v1", "zwp_idle_inhibit_manager_v1"]);
        let own = Some(Caps::of(&[Cap::Workspaces, Cap::Windows]));
        let (caps, problems) = available(own, &present, "-windows,-stay_awake");
        assert_eq!(caps, Caps::of(&[Cap::Workspaces, Cap::Blur]));
        assert!(problems.is_empty());
        // No backend: nothing holds, whatever the globals say.
        assert_eq!(available(None, &present, "").0, Caps::default());
        assert_eq!(
            available(own, &Globals::default(), "-blur").0,
            Caps::of(&[Cap::Workspaces, Cap::Windows])
        );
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
