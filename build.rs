// Writes the table of files embedded in the binary: the JS layer, built-in widgets and the default
// config (`js/`, served as `lunebar:/<path>`) and the CSS (`data/`), so a new file needs no
// registration (architecture.md, "One executable").
use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::{env, fs};

const ROOTS: &[(&str, &[&str])] = &[("js", &["js", "mjs"]), ("data", &["css"])];

fn main() {
    let manifest = PathBuf::from(env::var("CARGO_MANIFEST_DIR").expect("set by cargo"));
    let mut table = String::from("pub static FILES: &[(&str, &str)] = &[\n");
    for (root, extensions) in ROOTS {
        println!("cargo:rerun-if-changed={root}");
        let dir = manifest.join(root);
        let mut files = Vec::new();
        collect(&dir, extensions, &mut files);
        files.sort();
        for file in files {
            add_entry(&mut table, root, &dir, &file);
        }
    }
    table.push_str("];\n");
    let out = PathBuf::from(env::var("OUT_DIR").expect("set by cargo")).join("embedded.rs");
    fs::write(out, table).expect("OUT_DIR is writable");
}

// `js/lunebar/index.js` as `("lunebar/index.js", ...)`; `data/style/base.css` as `("data/style/base.css", ...)`.
fn add_entry(table: &mut String, root: &str, dir: &Path, file: &Path) {
    let relative = file.strip_prefix(dir).expect("collected under dir");
    let relative = relative.to_str().expect("file names are UTF-8");
    let name = if root == "js" { relative.to_owned() } else { format!("{root}/{relative}") };
    let path = file.to_str().expect("paths are UTF-8");
    writeln!(table, "    ({name:?}, include_str!({path:?})),").expect("writing to a String");
}

fn collect(dir: &Path, extensions: &[&str], files: &mut Vec<PathBuf>) {
    let Ok(entries) = fs::read_dir(dir) else { return };
    for entry in entries.flatten() {
        let path = entry.path();
        if path.is_dir() {
            collect(&path, extensions, files);
        } else if path.extension().and_then(|e| e.to_str()).is_some_and(|e| extensions.contains(&e))
        {
            files.push(path);
        }
    }
}
