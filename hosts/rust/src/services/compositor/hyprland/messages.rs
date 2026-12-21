// Hyprland's `j/` replies, with only the fields Lunebar reads, and the snapshot made of them.
use serde::Deserialize;
use serde::de::DeserializeOwned;

/// The requests a snapshot is made of, in `Snapshot::parse`'s order.
pub const QUERIES: [&str; 6] =
    ["j/monitors", "j/workspaces", "j/clients", "j/devices", "j/activewindow", "j/submap"];

#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct Monitor {
    pub id: i64,
    pub name: String,
    pub focused: bool,
    #[serde(rename = "activeWorkspace")]
    pub active_workspace: WorkspaceRef,
}

#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct WorkspaceRef {
    pub id: i64,
}

#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct Workspace {
    pub id: i64,
    pub name: String,
    /// The monitor's name.
    pub monitor: String,
}

impl Workspace {
    pub fn special(&self) -> bool {
        self.name.starts_with("special:")
    }
}

#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct Client {
    pub address: String,
    pub mapped: bool,
    pub hidden: bool,
    pub workspace: WorkspaceRef,
    /// The monitor's id.
    pub monitor: i64,
    pub class: String,
    pub title: String,
    pub floating: bool,
    pub fullscreen: Fullscreen,
}

/// Flags since Hyprland 0.42 (1 maximized, 2 fullscreen), a boolean before.
#[derive(Clone, Debug, Deserialize, PartialEq)]
#[serde(untagged)]
pub enum Fullscreen {
    Flag(bool),
    Mode(i64),
}

impl Default for Fullscreen {
    fn default() -> Self {
        Fullscreen::Flag(false)
    }
}

impl Fullscreen {
    pub fn on(&self) -> bool {
        matches!(*self, Fullscreen::Flag(true))
            || matches!(*self, Fullscreen::Mode(m) if m & 2 != 0)
    }
}

#[derive(Clone, Debug, Default, Deserialize, PartialEq)]
pub struct Keyboard {
    /// The configured layouts, comma-separated: `us,de`.
    pub layout: String,
    #[serde(default)]
    pub active_layout_index: Option<usize>,
    pub main: bool,
}

#[derive(Deserialize)]
struct Devices {
    keyboards: Vec<Keyboard>,
}

// `{}` when no window has focus.
#[derive(Deserialize)]
struct ActiveWindow {
    address: Option<String>,
}

#[derive(Deserialize)]
struct Status {
    #[serde(rename = "configProvider")]
    config_provider: Option<String>,
}

/// Hyprland's state from one round of `QUERIES`.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Snapshot {
    pub monitors: Vec<Monitor>,
    pub workspaces: Vec<Workspace>,
    pub clients: Vec<Client>,
    pub keyboard: Option<Keyboard>,
    /// The focused window's id.
    pub active: Option<String>,
    /// `None` in the default submap.
    pub submap: Option<String>,
}

impl Snapshot {
    /// The snapshot from the replies to `QUERIES`, in order.
    pub fn parse(replies: &[String]) -> Result<Self, String> {
        let [monitors, workspaces, clients, devices, active, submap] = replies else {
            return Err(format!("{} replies for {} queries", replies.len(), QUERIES.len()));
        };
        let keyboards = json::<Devices>(devices, "j/devices")?.keyboards;
        Ok(Self {
            monitors: json(monitors, "j/monitors")?,
            workspaces: json(workspaces, "j/workspaces")?,
            clients: json(clients, "j/clients")?,
            keyboard: keyboards.iter().find(|k| k.main).or(keyboards.first()).cloned(),
            active: json::<ActiveWindow>(active, "j/activewindow")?
                .address
                .map(|a| id(&a).to_owned()),
            submap: submap_name(json(submap, "j/submap")?),
        })
    }
}

/// Dispatches take Lua when Hyprland runs a Lua config: `j/status` says which config is in use,
/// and a Hyprland without Lua doesn't know the request.
pub fn lua_config(status: &str) -> bool {
    serde_json::from_str::<Status>(status)
        .is_ok_and(|s| s.config_provider.as_deref() == Some("lua"))
}

/// A window's id: its address without `0x`, as events write it.
pub fn id(address: &str) -> &str {
    address.trim_start_matches("0x")
}

/// `submap>>` names it, empty for the default; `j/submap` says `default`.
pub fn submap_name(name: String) -> Option<String> {
    (!name.is_empty() && name != "default").then_some(name)
}

fn json<T: DeserializeOwned>(reply: &str, query: &str) -> Result<T, String> {
    serde_json::from_str(reply).map_err(|e| format!("{query}: {e}: {}", first_line(reply)))
}

fn first_line(text: &str) -> &str {
    text.lines().next().unwrap_or_default()
}

#[cfg(test)]
mod tests {
    use super::*;

    pub fn replies() -> Vec<String> {
        crate::services::compositor::hyprland::tests::SNAPSHOT
            .iter()
            .map(|(_, r)| (*r).to_owned())
            .collect()
    }

    #[test]
    fn a_snapshot_parses_from_hyprland_0_57() {
        let snapshot = Snapshot::parse(&replies()).expect("a snapshot");
        assert_eq!(snapshot.monitors[0].name, "DP-1");
        assert_eq!(snapshot.workspaces.iter().filter(|w| w.special()).count(), 1);
        assert!(snapshot.clients[1].fullscreen.on());
        assert_eq!(snapshot.keyboard.map(|k| k.layout), Some("us,de".into()));
        assert_eq!(snapshot.active.as_deref(), Some("5653edaa7970"));
        assert_eq!(snapshot.submap, None);
    }

    #[test]
    fn a_bad_reply_names_its_query() {
        let mut bad = replies();
        bad[2] = "unknown request".into();
        let error = Snapshot::parse(&bad).unwrap_err();
        assert!(error.starts_with("j/clients: "), "{error}");
        assert!(error.ends_with("unknown request"), "{error}");
    }

    #[test]
    fn no_focused_window_and_old_fullscreen_flags() {
        let mut replies = replies();
        replies[4] = "{}".into();
        assert_eq!(Snapshot::parse(&replies).map(|s| s.active), Ok(None));
        let flag: Fullscreen = serde_json::from_str("true").expect("a flag");
        assert!(flag.on() && !Fullscreen::Mode(0).on());
    }

    #[test]
    fn a_maximized_window_is_not_fullscreen() {
        assert!(!Fullscreen::Mode(1).on());
        assert!(Fullscreen::Mode(2).on() && Fullscreen::Mode(3).on());
    }

    #[test]
    fn the_config_provider_picks_the_dispatch_syntax() {
        assert!(lua_config(r#"{"configProvider": "lua", "backend": "wayland"}"#));
        assert!(!lua_config(r#"{"configProvider": "hyprlang"}"#));
        assert!(!lua_config("unknown request"));
    }

    #[test]
    fn the_default_submap_is_none() {
        assert_eq!(submap_name("default".into()), None);
        assert_eq!(submap_name(String::new()), None);
        assert_eq!(submap_name("resize".into()), Some("resize".into()));
    }
}
