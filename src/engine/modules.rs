// Module names and sources (architecture.md, "The JS engine"): built-ins are embedded and named
// `lunebar:/<path>`; the config's files are absolute paths. The loader records every file it
// reads, which is the list of files to watch for reload.
use std::cell::RefCell;
use std::fs;

/// The prefix of embedded modules' names.
pub const BUILT_IN: &str = "lunebar:/";
/// What `import ... from 'lunebar'` loads.
pub const LAYER: &str = "lunebar:/lunebar/index.js";

pub struct ModuleLoader {
    embedded: &'static [(&'static str, &'static str)],
    loaded: RefCell<Vec<String>>,
}

impl ModuleLoader {
    pub fn new(embedded: &'static [(&'static str, &'static str)]) -> Self {
        Self { embedded, loaded: RefCell::new(Vec::new()) }
    }

    /// The name `name` imported from the module `base` refers to.
    pub fn resolve(&self, base: &str, name: &str) -> Result<String, String> {
        if name == "lunebar" {
            return Ok(LAYER.to_owned());
        }
        if let Some(path) = name.strip_prefix(BUILT_IN) {
            return Ok(format!("{BUILT_IN}{}", normalize(path)));
        }
        if let Some(path) = name.strip_prefix("file://") {
            return Ok(normalize(&percent_decode(path)));
        }
        if name.starts_with('/') {
            return Ok(normalize(name));
        }
        if name.starts_with("./") || name.starts_with("../") {
            return Ok(relative_to(base, name));
        }
        Err(format!(
            "can't resolve '{name}': imports are relative ('./{name}.js'), absolute, or 'lunebar'"
        ))
    }

    /// The source of the module `name`, as `resolve` returned it.
    pub fn load(&self, name: &str) -> Result<String, String> {
        if let Some(path) = name.strip_prefix(BUILT_IN) {
            return self
                .embedded(path)
                .map(str::to_owned)
                .ok_or_else(|| format!("no built-in module {name}"));
        }
        let source = fs::read_to_string(name).map_err(|e| format!("can't read {name}: {e}"))?;
        let mut loaded = self.loaded.borrow_mut();
        if !loaded.iter().any(|p| p == name) {
            loaded.push(name.to_owned());
        }
        Ok(source)
    }

    /// An embedded file by its path under `js/` (`lunebar/index.js`) or `data/...`.
    pub fn embedded(&self, path: &str) -> Option<&'static str> {
        self.embedded.iter().find(|(p, _)| *p == path).map(|(_, s)| *s)
    }

    /// The config files read so far, in the order they loaded.
    pub fn loaded(&self) -> Vec<String> {
        self.loaded.borrow().clone()
    }
}

// `name` against the folder of `base`, keeping a built-in base's prefix.
fn relative_to(base: &str, name: &str) -> String {
    let (prefix, path) = match base.strip_prefix(BUILT_IN) {
        Some(rest) => (BUILT_IN, format!("/{rest}")),
        None => ("", base.to_owned()),
    };
    let folder = path.rsplit_once('/').map_or("", |(dir, _)| dir);
    let joined = normalize(&format!("{folder}/{name}"));
    match prefix {
        "" => joined,
        _ => format!("{prefix}{}", joined.trim_start_matches('/')),
    }
}

/// `path` without `.` and `..` segments or repeated slashes; a leading slash stays.
pub fn normalize(path: &str) -> String {
    let mut parts: Vec<&str> = Vec::new();
    for part in path.split('/') {
        match part {
            "" | "." => {}
            ".." => {
                parts.pop();
            }
            p => parts.push(p),
        }
    }
    let joined = parts.join("/");
    if path.starts_with('/') { format!("/{joined}") } else { joined }
}

fn percent_decode(text: &str) -> String {
    let bytes = text.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0;
    while i < bytes.len() {
        let hex = bytes.get(i + 1..i + 3).and_then(|h| std::str::from_utf8(h).ok());
        match (bytes[i], hex.and_then(|h| u8::from_str_radix(h, 16).ok())) {
            (b'%', Some(byte)) => {
                out.push(byte);
                i += 3;
            }
            (b, _) => {
                out.push(b);
                i += 1;
            }
        }
    }
    String::from_utf8_lossy(&out).into_owned()
}

#[cfg(test)]
mod tests {
    use super::*;

    static FILES: &[(&str, &str)] =
        &[("lunebar/index.js", "export {}"), ("lunebar/widgets/box.js", "")];

    fn loader() -> ModuleLoader {
        ModuleLoader::new(FILES)
    }

    #[test]
    fn the_layer_by_its_bare_name() {
        assert_eq!(loader().resolve("/home/u/init.js", "lunebar").unwrap(), LAYER);
    }

    #[test]
    fn relative_imports_resolve_against_the_importing_module() {
        let l = loader();
        assert_eq!(
            l.resolve("/home/u/cfg/init.js", "./widgets/a.js").unwrap(),
            "/home/u/cfg/widgets/a.js"
        );
        assert_eq!(l.resolve("/home/u/cfg/w/a.js", "../b.js").unwrap(), "/home/u/cfg/b.js");
        assert_eq!(
            l.resolve("lunebar:/lunebar/widgets/box.js", "../owner.js").unwrap(),
            "lunebar:/lunebar/owner.js"
        );
        assert_eq!(
            l.resolve("lunebar:/lunebar/index.js", "./vendor/a/i.mjs").unwrap(),
            "lunebar:/lunebar/vendor/a/i.mjs"
        );
    }

    #[test]
    fn file_uris_and_absolute_paths() {
        let l = loader();
        assert_eq!(
            l.resolve("", "file:///home/u/my%20cfg/init.js").unwrap(),
            "/home/u/my cfg/init.js"
        );
        assert_eq!(l.resolve("", "/home/u/./x/../init.js").unwrap(), "/home/u/init.js");
    }

    #[test]
    fn bare_names_other_than_lunebar_are_errors() {
        assert!(
            loader()
                .resolve("/a/init.js", "lodash")
                .unwrap_err()
                .contains("can't resolve 'lodash'")
        );
    }

    #[test]
    fn loading_records_config_files_once() {
        let dir = std::env::temp_dir().join(format!("lunebar-modules-{}", std::process::id()));
        fs::create_dir_all(&dir).unwrap();
        let file = dir.join("init.js");
        fs::write(&file, "export default {}").unwrap();
        let l = loader();
        let name = file.to_str().unwrap();
        assert_eq!(l.load(name).unwrap(), "export default {}");
        l.load(name).unwrap();
        assert_eq!(l.loaded(), vec![name.to_owned()]);
        assert!(l.load(LAYER).is_ok());
        assert_eq!(l.loaded().len(), 1, "built-ins aren't the config's");
        fs::remove_dir_all(dir).unwrap();
    }
}
