// hwmon (services.md, "`sensors` reads hwmon directly"): every chip under /sys/class/hwmon, by its
// `name` file (the `hwmonN` numbers change between boots), and its temperatures, fans, voltages,
// currents and power, in °C, rpm, V, A and W. A chip or reading that can't be read is skipped
// alone; the rest stand.
use std::path::{Path, PathBuf};

use super::{Kind, Reading};

/// The sysfs prefix of each kind, and how many of its files' units make one of ours.
const KINDS: [(Kind, &str, f64); 5] = [
    (Kind::Temperature, "temp", 1e3),
    (Kind::Fan, "fan", 1.0),
    (Kind::Voltage, "in", 1e3),
    (Kind::Current, "curr", 1e3),
    (Kind::Power, "power", 1e6),
];

/// Every chip's readings under `root`, chips by name then device (an order that holds across
/// boots), readings by kind then number.
pub fn read(root: &Path) -> Vec<Reading> {
    let Ok(dir) = std::fs::read_dir(root) else { return Vec::new() };
    let mut chips: Vec<Chip> = dir.filter_map(|e| Chip::at(e.ok()?.path())).collect();
    chips.sort_by(|a, b| (&a.name, &a.device, &a.path).cmp(&(&b.name, &b.device, &b.path)));
    let ids = chip_ids(&chips);
    chips.iter().zip(ids).flat_map(|(chip, id)| chip.readings(&id)).collect()
}

struct Chip {
    path: PathBuf,
    name: String,
    /// Its device's name (`0000:0a:00.0`, `nvme0`), telling apart chips of one name.
    device: Option<String>,
    /// Its files' names, listed once.
    files: Vec<String>,
}

impl Chip {
    fn at(path: PathBuf) -> Option<Self> {
        let name = text(&path.join("name"))?;
        let device = std::fs::canonicalize(path.join("device")).ok();
        let device = device.and_then(|d| Some(d.file_name()?.to_str()?.to_owned()));
        let files = std::fs::read_dir(&path).ok()?;
        let files = files.filter_map(|e| e.ok()?.file_name().into_string().ok()).collect();
        Some(Self { path, name, device, files })
    }

    fn folder(&self) -> &str {
        self.path.file_name().and_then(|f| f.to_str()).unwrap_or_default()
    }

    fn readings(&self, id: &str) -> Vec<Reading> {
        KINDS
            .iter()
            .flat_map(|&(kind, prefix, unit)| self.of_kind(id, kind, prefix, unit))
            .collect()
    }

    // The kind's inputs, by number. An input that can't be read (a header with nothing plugged in
    // reads ENODATA) is left out. Ids name the input, not the label: labels repeat across kinds
    // (asusec's `CPU` temperature and `CPU` current).
    fn of_kind(&self, id: &str, kind: Kind, prefix: &str, unit: f64) -> Vec<Reading> {
        // Divided, not multiplied by a fraction: 237 / 1000 is 0.237, 237 * 0.001 is not quite.
        let value = |file: String| number(&self.path.join(file)).map(|n| n / unit);
        let reading = |input: String| {
            let now =
                value(format!("{input}_input")).or_else(|| value(format!("{input}_average")))?;
            let high = value(format!("{input}_max")).or_else(|| value(format!("{input}_cap")));
            Some(Reading {
                id: format!("{id}/{input}"),
                chip: self.name.clone(),
                label: text(&self.path.join(format!("{input}_label"))).unwrap_or(input.clone()),
                kind,
                value: now,
                high: high.filter(|&h| known(kind, h)),
                critical: value(format!("{input}_crit")).filter(|&c| known(kind, c)),
            })
        };
        self.inputs(prefix).into_iter().filter_map(reading).collect()
    }

    // `temp1`, `temp3`, `temp10`: the names with an `_input` or `_average` file, by number.
    fn inputs(&self, prefix: &str) -> Vec<String> {
        let mut numbers: Vec<u32> = self
            .files
            .iter()
            .filter_map(|file| {
                let input =
                    file.strip_suffix("_input").or_else(|| file.strip_suffix("_average"))?;
                input.strip_prefix(prefix)?.parse().ok()
            })
            .collect();
        numbers.sort_unstable();
        numbers.dedup();
        numbers.into_iter().map(|n| format!("{prefix}{n}")).collect()
    }
}

// A chip's id is its name, with its device after an `@` when another chip has the same name (two
// NVMe drives): stable across boots, unlike `hwmonN`. Without a device to tell them apart, the
// `hwmonN` folder does: unique, if not stable.
fn chip_ids(chips: &[Chip]) -> Vec<String> {
    let count = |f: &dyn Fn(&Chip) -> bool| chips.iter().filter(|o| f(o)).count();
    chips
        .iter()
        .map(|c| {
            if count(&|o| o.name == c.name) == 1 {
                return c.name.clone();
            }
            match &c.device {
                Some(d) if count(&|o| o.name == c.name && o.device == c.device) == 1 => {
                    format!("{}@{d}", c.name)
                }
                _ => format!("{}@{}", c.name, c.folder()),
            }
        })
        .collect()
}

// A limit the driver left unset: -273.15 °C (absolute zero) for temperatures, 0 for the rest.
// NVMe drives write 65535 K (65261.85 °C) for a limit they don't have.
fn known(kind: Kind, limit: f64) -> bool {
    match kind {
        Kind::Temperature => limit > -273.0 && limit < 250.0,
        _ => limit > 0.0,
    }
}

fn text(path: &Path) -> Option<String> {
    let t = std::fs::read_to_string(path).ok()?;
    Some(t.trim().to_owned()).filter(|t| !t.is_empty())
}

fn number(path: &Path) -> Option<f64> {
    text(path)?.parse().ok()
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::sysfs::Tree;

    #[test]
    fn readings_in_our_units_with_labels_and_limits() {
        let tree = Tree::new();
        tree.chip(
            "hwmon1",
            "amdgpu",
            Some("0000:0a:00.0"),
            &[
                ("temp1_input", "38000"),
                ("temp1_label", "edge"),
                ("temp1_crit", "100000"),
                ("temp1_crit_hyst", "-273150"),
                ("fan1_input", "0"),
                ("fan1_max", "3000"),
                ("in0_input", "661"),
                ("in0_label", "vddgfx"),
                ("power1_average", "13000000"),
                ("power1_cap", "170000000"),
                ("power1_label", "PPT"),
            ],
        );
        let found = read(tree.root());
        let ids: Vec<&str> = found.iter().map(|r| r.id.as_str()).collect();
        assert_eq!(ids, ["amdgpu/temp1", "amdgpu/fan1", "amdgpu/in0", "amdgpu/power1"]);
        assert_eq!(found[0].label, "edge");
        assert_eq!((found[0].value, found[0].critical, found[0].high), (38.0, Some(100.0), None));
        assert_eq!((found[1].kind, found[1].value, found[1].high), (Kind::Fan, 0.0, Some(3000.0)));
        assert_eq!((found[1].label.as_str(), found[2].value), ("fan1", 0.661));
        assert_eq!(
            (found[3].kind, found[3].value, found[3].high),
            (Kind::Power, 13.0, Some(170.0))
        );
    }

    #[test]
    fn an_unreadable_input_or_chip_is_skipped_alone() {
        let tree = Tree::new();
        tree.chip(
            "hwmon3",
            "asusec",
            None,
            &[
                ("temp1_input", "44000"),
                ("temp1_label", "Chipset"),
                ("temp2_input", "35000"),
                ("temp2_label", "CPU"),
                ("temp4_label", "T_Sensor"),
                ("temp4_input", ""),
                ("curr1_input", "1000"),
                ("curr1_label", "CPU"),
            ],
        );
        tree.chip("hwmon4", "asus", None, &[]);
        tree.dir("hwmon9");
        let ids: Vec<String> = read(tree.root()).into_iter().map(|r| r.id).collect();
        assert_eq!(
            ids,
            ["asusec/temp1", "asusec/temp2", "asusec/curr1"],
            "no T_Sensor, no empty chip, no chip without a name; two `CPU` labels, two ids",
        );
    }

    #[test]
    fn chips_sharing_a_name_are_told_apart_by_device() {
        let tree = Tree::new();
        tree.chip(
            "hwmon0",
            "nvme",
            Some("nvme0"),
            &[("temp1_input", "39000"), ("temp1_max", "65261850")],
        );
        tree.chip("hwmon7", "nvme", Some("nvme1"), &[("temp1_input", "41000")]);
        tree.chip("hwmon2", "k10temp", Some("0000:00:18.3"), &[("temp1_input", "35000")]);
        let found = read(tree.root());
        let ids: Vec<&str> = found.iter().map(|r| r.id.as_str()).collect();
        assert_eq!(ids, ["k10temp/temp1", "nvme@nvme0/temp1", "nvme@nvme1/temp1"]);
        assert_eq!(found[1].high, None, "an NVMe drive's 65535 K is no limit");
    }

    #[test]
    fn chips_sharing_a_name_and_no_device_are_told_apart_by_folder() {
        let tree = Tree::new();
        tree.chip("hwmon3", "acpitz", None, &[("temp1_input", "30000")]);
        tree.chip("hwmon5", "acpitz", None, &[("temp1_input", "31000")]);
        let ids: Vec<String> = read(tree.root()).into_iter().map(|r| r.id).collect();
        assert_eq!(ids, ["acpitz@hwmon3/temp1", "acpitz@hwmon5/temp1"]);
    }

    #[test]
    fn inputs_count_in_number_order() {
        let tree = Tree::new();
        tree.chip("hwmon0", "nct6798", None, &[("temp10_input", "1000"), ("temp9_input", "2000")]);
        let ids: Vec<String> = read(tree.root()).into_iter().map(|r| r.id).collect();
        assert_eq!(ids, ["nct6798/temp9", "nct6798/temp10"]);
    }

    #[test]
    fn no_root_is_no_readings() {
        assert!(read(Path::new("/no/such/dir")).is_empty());
    }

    // Whatever this machine has (none in a CI container): its ids are unique.
    #[test]
    fn this_machines_ids_are_unique() {
        let found = read(Path::new("/sys/class/hwmon"));
        let mut ids: Vec<&str> = found.iter().map(|r| r.id.as_str()).collect();
        ids.sort_unstable();
        ids.dedup();
        assert_eq!(ids.len(), found.len());
    }
}
