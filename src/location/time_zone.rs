// The system time zone as a location (services.md, `svc.location`): its IANA name, the coordinates
// of its principal city from tzdata, and a watch on the file that says which zone it is.
use std::fs;
use std::path::{Path, PathBuf};

use gtk::gio;
use gtk::gio::prelude::*;

use super::zones;

/// The local zone's IANA name: `TZ` when set (`Europe/Berlin`, `:Europe/Berlin` or a path under
/// a zoneinfo folder), else the system's.
pub fn local_zone(env: impl Fn(&str) -> Option<String>) -> Option<String> {
    match env("TZ").filter(|tz| !tz.is_empty()) {
        Some(tz) => Some(named(&tz).to_owned()),
        None => iana_time_zone::get_timezone()
            .inspect_err(|e| log::info!(target: "location", "no system time zone: {e}"))
            .ok(),
    }
}

fn named(tz: &str) -> &str {
    let tz = tz.strip_prefix(':').unwrap_or(tz);
    tz.split_once("zoneinfo/").map_or(tz, |(_, name)| name)
}

/// tzdata's folder: `TZDIR`, else `/usr/share/zoneinfo`.
pub fn tzdata_dir(env: impl Fn(&str) -> Option<String>) -> PathBuf {
    env("TZDIR").filter(|d| !d.is_empty()).unwrap_or_else(|| "/usr/share/zoneinfo".into()).into()
}

/// Where `zone`'s principal city is, from tzdata in `dir`: blocking reads, for the pool.
pub fn coordinates(dir: &Path, zone: &str) -> Option<(f64, f64)> {
    let table = fs::read_to_string(dir.join("zone1970.tab"))
        .inspect_err(
            |e| log::info!(target: "location", "no zone1970.tab in {}: {e}", dir.display()),
        )
        .ok()?;
    zones::coordinates(&table, zone).or_else(|| {
        let zi = fs::read_to_string(dir.join("tzdata.zi")).ok()?;
        zones::coordinates(&table, zones::link_target(&zi, zone)?)
    })
}

/// Calls `f` when the file at `path` changes, is replaced or goes, until dropped.
pub struct Watch {
    monitor: gio::FileMonitor,
}

impl Watch {
    pub fn new(path: &Path, f: impl Fn() + 'static) -> Option<Self> {
        let file = gio::File::for_path(path);
        let monitor = file
            .monitor_file(gio::FileMonitorFlags::WATCH_MOVES, gio::Cancellable::NONE)
            .inspect_err(|e| log::info!(target: "location", "can't watch {}: {e}", path.display()))
            .ok()?;
        monitor.connect_changed(move |_, _, _, _| f());
        Some(Self { monitor })
    }
}

impl Drop for Watch {
    fn drop(&mut self) {
        self.monitor.cancel();
    }
}

#[cfg(test)]
mod tests {
    use std::cell::Cell;
    use std::rc::Rc;

    use super::*;
    use crate::testing::{env, on_main_context, run_until, temp_dir};

    #[test]
    fn tz_names_the_zone_in_any_of_its_forms() {
        for tz in ["Europe/Berlin", ":Europe/Berlin", "/usr/share/zoneinfo/Europe/Berlin"] {
            assert_eq!(local_zone(env(&[("TZ", tz)])).as_deref(), Some("Europe/Berlin"), "{tz}");
        }
    }

    #[test]
    fn tzdir_moves_tzdata() {
        assert_eq!(tzdata_dir(env(&[("TZDIR", "/nix/zoneinfo")])), Path::new("/nix/zoneinfo"));
        assert_eq!(tzdata_dir(env(&[])), Path::new("/usr/share/zoneinfo"));
    }

    #[test]
    fn a_link_is_located_at_its_target_and_missing_tzdata_is_none() {
        let dir = temp_dir();
        assert_eq!(coordinates(dir.path(), "Europe/Berlin"), None);
        let table = "IN\t+2232+08822\tAsia/Kolkata\n";
        fs::write(dir.path().join("zone1970.tab"), table).expect("written");
        assert_eq!(coordinates(dir.path(), "Asia/Calcutta"), None, "no tzdata.zi");
        fs::write(dir.path().join("tzdata.zi"), "L Asia/Kolkata Asia/Calcutta\n").expect("written");
        let found = coordinates(dir.path(), "Asia/Calcutta").expect("found through the link");
        assert!((found.0 - 22.533_333).abs() < 1e-3 && (found.1 - 88.366_667).abs() < 1e-3);
    }

    #[test]
    fn replacing_the_link_is_seen_until_the_watch_is_dropped() {
        on_main_context(|| {
            let dir = temp_dir();
            let link = dir.path().join("localtime");
            std::os::unix::fs::symlink("zoneinfo/Europe/Berlin", &link).expect("linked");
            let changes = Rc::new(Cell::new(0));
            let counted = changes.clone();
            let watch = Watch::new(&link, move || counted.set(counted.get() + 1));
            relink(dir.path(), "zoneinfo/Asia/Tokyo");
            assert!(run_until(|| changes.get() > 0), "the change was seen");
            drop(watch);
            crate::testing::spin(10);
            let seen = changes.get();
            relink(dir.path(), "zoneinfo/Europe/Paris");
            crate::testing::spin(10);
            assert_eq!(changes.get(), seen);
        });
    }

    // As timedatectl does: a new link renamed over the old one.
    fn relink(dir: &Path, target: &str) {
        let new = dir.join("localtime.new");
        std::os::unix::fs::symlink(target, &new).expect("linked");
        fs::rename(&new, dir.join("localtime")).expect("renamed");
    }
}
