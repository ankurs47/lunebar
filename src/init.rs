// `lunebar init` (config.md, "Editor support"): a starter config and the types an editor checks it
// against, embedded so they match the binary. Starter files that exist are kept; `types/` is
// always rewritten, so after an upgrade `lunebar init --types` brings it up to date.
use std::fs::OpenOptions;
use std::io::{self, Write as _};
use std::path::{Path, PathBuf};

/// A file `init` writes: its path in the config folder and its text.
type File = (&'static str, &'static str);

const STARTER: [File; 4] = [
    ("init.js", include_str!("../data/init/init.js")),
    ("style.css", include_str!("../data/init/style.css")),
    ("jsconfig.json", include_str!("../data/init/jsconfig.json")),
    ("matugen/colors.css", include_str!("../data/init/matugen/colors.css")),
];

const TYPES: [File; 2] = [
    ("types/lunebar.d.ts", include_str!("../types/lunebar.d.ts")),
    ("types/globals.d.ts", include_str!("../types/globals.d.ts")),
];

/// What `init` did with one file.
#[derive(Debug, PartialEq)]
pub enum Outcome {
    Written,
    /// A starter file that was there already.
    Kept,
}

/// Writes the starter files that don't exist in `dir` (unless `types_only`) and `types/`, making
/// folders as needed; each file's path and what happened to it, in order. The error names the
/// file that couldn't be written.
pub fn write(dir: &Path, types_only: bool) -> Result<Vec<(PathBuf, Outcome)>, String> {
    let mut done = Vec::new();
    let starter = if types_only { &[][..] } else { &STARTER[..] };
    for (name, text) in starter {
        let path = dir.join(name);
        let outcome = create(&path, text).map_err(|e| format!("{}: {e}", path.display()))?;
        done.push((path, outcome));
    }
    for (name, text) in TYPES {
        let path = dir.join(name);
        replace(&path, text).map_err(|e| format!("{}: {e}", path.display()))?;
        done.push((path, Outcome::Written));
    }
    Ok(done)
}

fn create(path: &Path, text: &str) -> io::Result<Outcome> {
    make_parent(path)?;
    match OpenOptions::new().write(true).create_new(true).open(path) {
        Ok(mut file) => file.write_all(text.as_bytes()).map(|()| Outcome::Written),
        Err(e) if e.kind() == io::ErrorKind::AlreadyExists => Ok(Outcome::Kept),
        Err(e) => Err(e),
    }
}

fn replace(path: &Path, text: &str) -> io::Result<()> {
    make_parent(path)?;
    std::fs::write(path, text)
}

fn make_parent(path: &Path) -> io::Result<()> {
    match path.parent() {
        Some(parent) => std::fs::create_dir_all(parent),
        None => Ok(()),
    }
}

#[cfg(test)]
mod tests {
    use serde_json::Value as Json;

    use super::*;

    fn names(done: &[(PathBuf, Outcome)], dir: &Path, outcome: Outcome) -> Vec<String> {
        done.iter()
            .filter(|(_, o)| *o == outcome)
            .map(|(p, _)| p.strip_prefix(dir).unwrap().to_string_lossy().into_owned())
            .collect()
    }

    #[test]
    fn writes_the_starter_config_and_the_types() {
        let dir = tempfile::tempdir().unwrap();
        let done = write(dir.path(), false).unwrap();
        assert_eq!(
            names(&done, dir.path(), Outcome::Written),
            [
                "init.js",
                "style.css",
                "jsconfig.json",
                "matugen/colors.css",
                "types/lunebar.d.ts",
                "types/globals.d.ts"
            ]
        );
        let types = std::fs::read_to_string(dir.path().join("types/lunebar.d.ts")).unwrap();
        assert!(types.contains("type ConfigOverride"));
    }

    #[test]
    fn keeps_starter_files_that_exist_and_rewrites_the_types() {
        let dir = tempfile::tempdir().unwrap();
        std::fs::write(dir.path().join("init.js"), "mine").unwrap();
        std::fs::create_dir(dir.path().join("types")).unwrap();
        std::fs::write(dir.path().join("types/lunebar.d.ts"), "old").unwrap();
        let done = write(dir.path(), false).unwrap();
        assert_eq!(names(&done, dir.path(), Outcome::Kept), ["init.js"]);
        assert_eq!(std::fs::read_to_string(dir.path().join("init.js")).unwrap(), "mine");
        assert_eq!(
            std::fs::read_to_string(dir.path().join("types/lunebar.d.ts")).unwrap(),
            TYPES[0].1
        );
    }

    #[test]
    fn types_only_writes_nothing_else() {
        let dir = tempfile::tempdir().unwrap();
        let done = write(dir.path(), true).unwrap();
        assert_eq!(
            names(&done, dir.path(), Outcome::Written),
            ["types/lunebar.d.ts", "types/globals.d.ts"]
        );
        assert!(!dir.path().join("init.js").exists());
    }

    #[test]
    fn an_unwritable_folder_is_an_error() {
        let dir = tempfile::tempdir().unwrap();
        std::fs::write(dir.path().join("file"), "").unwrap();
        assert!(write(&dir.path().join("file"), false).is_err());
    }

    // The settings the repo checks configs with (tools/types/jsconfig.json) are those a user's
    // editor gets, but for where the files are.
    #[test]
    fn the_starter_jsconfig_has_the_settings_configs_are_checked_with() {
        let options = |text: &str| {
            let mut json: Json = serde_json::from_str(text).unwrap();
            json["compilerOptions"].as_object_mut().unwrap().remove("paths");
            json["compilerOptions"].take()
        };
        let repo = include_str!("../tools/types/jsconfig.json");
        assert_eq!(options(STARTER[2].1), options(repo));
    }
}
