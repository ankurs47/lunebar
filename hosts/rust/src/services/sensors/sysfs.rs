// A sysfs class folder for tests: hwmon chips (or thermal zones) as folders of one-value files, a
// chip's `device` a link to a folder named as its device.
use std::path::{Path, PathBuf};

use crate::testing::{TempDir, temp_dir};

pub struct Tree {
    dir: TempDir,
    class: PathBuf,
}

impl Default for Tree {
    fn default() -> Self {
        Self::new()
    }
}

impl Tree {
    pub fn new() -> Self {
        let dir = temp_dir();
        let class = dir.path().join("class");
        std::fs::create_dir(&class).expect("a class folder");
        std::fs::create_dir(dir.path().join("devices")).expect("a devices folder");
        Self { dir, class }
    }

    /// The class folder, as `/sys/class/hwmon` is.
    pub fn root(&self) -> &Path {
        &self.class
    }

    /// An empty folder under the class.
    pub fn dir(&self, name: &str) {
        std::fs::create_dir(self.root().join(name)).expect("a folder");
    }

    /// Chip `folder` with `name`, its `device` linked when given, and `files`.
    pub fn chip(&self, folder: &str, name: &str, device: Option<&str>, files: &[(&str, &str)]) {
        self.dir(folder);
        let chip = self.root().join(folder);
        self.files(folder, &[("name", name)]);
        self.files(folder, files);
        if let Some(device) = device {
            let target = self.dir.path().join("devices").join(device);
            std::fs::create_dir_all(&target).expect("a device folder");
            std::os::unix::fs::symlink(target, chip.join("device")).expect("a device link");
        }
    }

    /// Writes `files` into `folder`, each a line.
    pub fn files(&self, folder: &str, files: &[(&str, &str)]) {
        for (file, text) in files {
            std::fs::write(self.root().join(folder).join(file), format!("{text}\n"))
                .expect("a file");
        }
    }
}
