// Laptop backlights as sysfs shows them: `/sys/class/backlight/<name>/{brightness,max_brightness}`,
// and the connector each lights. Reads are a few bytes, cheap enough to poll each second.
use std::fs;
use std::path::Path;

use super::{Display, Kind};

/// One backlight's raw level and range.
#[derive(Clone, Debug, PartialEq)]
pub(super) struct Backlight {
    pub name: String,
    pub raw: u32,
    pub max: u32,
    pub output: Option<String>,
}

impl Backlight {
    pub fn display(&self) -> Display {
        Display {
            id: format!("backlight:{}", self.name),
            name: "Built-in display".into(),
            kind: Kind::Backlight,
            level: Some(percent(self.raw, self.max)),
            output: self.output.clone(),
        }
    }
}

/// The backlights under `sys` (normally `/sys`), by name; none when it can't be read. A backlight
/// in `known` keeps its connector, so a poll reads two small files per backlight and no more.
pub(super) fn read_all(sys: &Path, known: &[Backlight]) -> Vec<Backlight> {
    let Ok(entries) = fs::read_dir(sys.join("class/backlight")) else { return Vec::new() };
    let mut names: Vec<String> =
        entries.flatten().filter_map(|e| e.file_name().into_string().ok()).collect();
    names.sort();
    let output_of = |name: &str| known.iter().find(|b| b.name == name)?.output.clone();
    names
        .into_iter()
        .filter_map(|name| {
            let output = output_of(&name);
            read_one(sys, name, output)
        })
        .collect()
}

fn read_one(sys: &Path, name: String, known_output: Option<String>) -> Option<Backlight> {
    let dir = sys.join("class/backlight").join(&name);
    let number = |file: &str| fs::read_to_string(dir.join(file)).ok()?.trim().parse::<u32>().ok();
    let max = number("max_brightness").filter(|m| *m > 0)?;
    let raw = number("brightness")?;
    let output = known_output.or_else(|| connector_of(&dir)).or_else(|| internal_connector(sys));
    Some(Backlight { name, raw, max, output })
}

// The connector the backlight's device is, when the driver puts it under one (i915:
// `device -> ../../card1-eDP-1`).
fn connector_of(dir: &Path) -> Option<String> {
    let device = fs::read_link(dir.join("device")).ok()?;
    connector_name(device.file_name()?.to_str()?)
}

// Otherwise (amdgpu, ACPI), the connected built-in panel.
fn internal_connector(sys: &Path) -> Option<String> {
    let mut entries: Vec<_> = fs::read_dir(sys.join("class/drm")).ok()?.flatten().collect();
    entries.sort_by_key(|e| e.file_name());
    entries.iter().find_map(|e| {
        let name = connector_name(e.file_name().to_str()?)?;
        let internal = ["eDP-", "LVDS-", "DSI-"].iter().any(|p| name.starts_with(p));
        let status = fs::read_to_string(e.path().join("status")).ok()?;
        (internal && status.trim() == "connected").then_some(name)
    })
}

/// `card1-eDP-1` → `eDP-1`, the name the compositor gives the output.
pub(super) fn connector_name(drm: &str) -> Option<String> {
    let (card, connector) = drm.split_once('-')?;
    let numbered = card.strip_prefix("card").is_some_and(|n| n.parse::<u32>().is_ok());
    numbered.then(|| connector.to_owned())
}

pub(super) fn percent(raw: u32, max: u32) -> u32 {
    (f64::from(raw) * 100.0 / f64::from(max.max(1))).round().min(100.0) as u32
}

pub(super) fn raw(percent: u32, max: u32) -> u32 {
    (f64::from(percent.min(100)) * f64::from(max) / 100.0).round() as u32
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::temp_dir;

    fn write(root: &Path, path: &str, text: &str) {
        let path = root.join(path);
        fs::create_dir_all(path.parent().expect("a parent")).expect("a folder");
        fs::write(path, text).expect("a file");
    }

    #[test]
    fn backlights_are_read_with_their_connector() {
        let sys = temp_dir();
        write(sys.path(), "class/backlight/intel_backlight/brightness", "9600\n");
        write(sys.path(), "class/backlight/intel_backlight/max_brightness", "19200\n");
        fs::create_dir_all(sys.path().join("devices/card1-eDP-1")).expect("a folder");
        std::os::unix::fs::symlink(
            sys.path().join("devices/card1-eDP-1"),
            sys.path().join("class/backlight/intel_backlight/device"),
        )
        .expect("a link");
        let all = read_all(sys.path(), &[]);
        assert_eq!(all.len(), 1);
        let display = all[0].display();
        assert_eq!(display.id, "backlight:intel_backlight");
        assert_eq!((display.level, display.output.as_deref()), (Some(50), Some("eDP-1")));
    }

    #[test]
    fn without_a_connector_the_connected_panel_is_taken() {
        let sys = temp_dir();
        write(sys.path(), "class/backlight/amdgpu_bl0/brightness", "255");
        write(sys.path(), "class/backlight/amdgpu_bl0/max_brightness", "255");
        write(sys.path(), "class/drm/card0-DP-1/status", "connected\n");
        write(sys.path(), "class/drm/card0-eDP-1/status", "connected\n");
        let all = read_all(sys.path(), &[]);
        assert_eq!(all[0].output.as_deref(), Some("eDP-1"));
        assert_eq!(all[0].display().level, Some(100));
    }

    #[test]
    fn a_known_backlight_keeps_its_connector_without_looking_again() {
        let sys = temp_dir();
        write(sys.path(), "class/backlight/amdgpu_bl0/brightness", "100");
        write(sys.path(), "class/backlight/amdgpu_bl0/max_brightness", "255");
        write(sys.path(), "class/drm/card0-eDP-1/status", "connected\n");
        let first = read_all(sys.path(), &[]);
        assert_eq!(first[0].output.as_deref(), Some("eDP-1"));
        fs::remove_dir_all(sys.path().join("class/drm")).expect("removed");
        assert_eq!(read_all(sys.path(), &first)[0].output.as_deref(), Some("eDP-1"));
        assert_eq!(read_all(sys.path(), &[])[0].output, None, "an unknown one is looked up");
    }

    #[test]
    fn unreadable_or_zero_range_backlights_are_left_out() {
        let sys = temp_dir();
        write(sys.path(), "class/backlight/broken/max_brightness", "0");
        write(sys.path(), "class/backlight/broken/brightness", "0");
        assert!(read_all(sys.path(), &[]).is_empty());
        assert!(read_all(&sys.path().join("missing"), &[]).is_empty());
    }

    #[test]
    fn levels_convert_both_ways() {
        assert_eq!((percent(1, 3), percent(0, 0)), (33, 0));
        assert_eq!((raw(50, 19200), raw(150, 255)), (9600, 255));
        assert_eq!(connector_name("card12-HDMI-A-1").as_deref(), Some("HDMI-A-1"));
        assert_eq!(connector_name("renderD128"), None);
    }
}
