// The config's icons/ folder (icons.md, "Overrides and styles"): a file there named after an icon
// replaces it, ahead of the embedded set and the icon theme: `lunebar-cpu-symbolic.svg` for
// `bar.icon.cpu`, `firefox.svg` for the theme's `firefox`. Looked up once per name and runtime, so a
// reload sees new files.
use std::cell::RefCell;
use std::collections::HashMap;
use std::path::PathBuf;

const EXTENSIONS: [&str; 2] = ["svg", "png"];

pub struct Overrides {
    dir: PathBuf,
    found: RefCell<HashMap<String, Option<PathBuf>>>,
}

impl Overrides {
    pub fn new(dir: PathBuf) -> Self {
        Self { dir, found: RefCell::default() }
    }

    /// The file replacing the icon `name`, if the folder has one.
    pub fn file(&self, name: &str) -> Option<PathBuf> {
        if name.is_empty() || name.contains('/') {
            return None;
        }
        let mut found = self.found.borrow_mut();
        found
            .entry(name.to_owned())
            .or_insert_with(|| {
                EXTENSIONS
                    .iter()
                    .map(|e| self.dir.join(format!("{name}.{e}")))
                    .find(|p| p.is_file())
            })
            .clone()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::TempDir;

    #[test]
    fn a_file_named_after_the_icon_replaces_it() {
        let temp = TempDir::new();
        let dir = temp.path().to_owned();
        std::fs::write(dir.join("lunebar-cpu-symbolic.svg"), "<svg/>").unwrap();
        std::fs::write(dir.join("firefox.png"), "").unwrap();
        let overrides = Overrides::new(dir.clone());
        assert_eq!(
            overrides.file("lunebar-cpu-symbolic"),
            Some(dir.join("lunebar-cpu-symbolic.svg"))
        );
        assert_eq!(overrides.file("firefox"), Some(dir.join("firefox.png")));
        assert_eq!(overrides.file("chromium"), None);
        assert_eq!(overrides.file("../firefox"), None);
    }

    #[test]
    fn each_name_is_looked_up_once() {
        let temp = TempDir::new();
        let dir = temp.path().to_owned();
        let overrides = Overrides::new(dir.clone());
        assert_eq!(overrides.file("cpu"), None);
        std::fs::write(dir.join("cpu.svg"), "<svg/>").unwrap();
        assert_eq!(overrides.file("cpu"), None);
    }
}
