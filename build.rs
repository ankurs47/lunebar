// Writes the table of files embedded in the binary: the JS layer, built-in widgets and the default
// config (`js/`, served as `lunebar:/<path>`) and the CSS (`data/`), so a new file needs no
// registration (architecture.md, "One executable"). The icons in `data/icons/` go into a GResource
// instead, where GTK's icon theme looks them up (icons.md).
#[path = "build/host.rs"]
mod host;
#[path = "build/services.rs"]
mod services;

use std::fmt::Write as _;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::{env, fs};

const ROOTS: &[(&str, &[&str])] = &[("js", &["js", "mjs"]), ("data", &["css"])];

/// Where the icons are in the GResource; the app adds it to the icon theme.
const ICON_PREFIX: &str = "/org/lunebar/icons";

fn main() {
    let manifest = PathBuf::from(env::var("CARGO_MANIFEST_DIR").expect("set by cargo"));
    embed_files(&manifest);
    compile_icons(&manifest);
    services::generate(&manifest);
    host::generate(&manifest);
}

fn embed_files(manifest: &Path) {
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

// `icons.gresource` in OUT_DIR, from a manifest listing every SVG in `data/icons/`. They sit at the
// prefix's root, not in a size folder, so GTK treats them as unthemed fallbacks: a theme can't
// shadow them, and their `lunebar-` names collide with nothing.
fn compile_icons(manifest: &Path) {
    let dir = manifest.join("data/icons");
    let mut files = Vec::new();
    collect(&dir, &["svg"], &mut files);
    files.sort();
    let mut xml = format!("<gresources><gresource prefix=\"{ICON_PREFIX}\">\n");
    for file in &files {
        let name = file.file_name().and_then(|n| n.to_str()).expect("file names are UTF-8");
        writeln!(xml, "<file>{name}</file>").expect("a String");
    }
    xml.push_str("</gresource></gresources>\n");
    let out = PathBuf::from(env::var("OUT_DIR").expect("set by cargo"));
    let manifest_xml = out.join("icons.gresource.xml");
    fs::write(&manifest_xml, xml).expect("OUT_DIR is writable");
    // `data/`, watched by embed_files, holds the icons.
    glib_compile_resources(&dir, &manifest_xml, &out.join("icons.gresource"));
    println!("cargo:rustc-env=LUNEBAR_ICON_PREFIX={ICON_PREFIX}");
}

// Not glib-build-tools: it watches the manifest, which this script writes, so Cargo saw the
// script's own output as a change and rebuilt the crate on every invocation (#335).
fn glib_compile_resources(sources: &Path, manifest_xml: &Path, target: &Path) {
    let status = Command::new("glib-compile-resources")
        .arg("--sourcedir")
        .arg(sources)
        .arg("--target")
        .arg(target)
        .arg(manifest_xml)
        .status()
        .expect("glib-compile-resources runs (libglib2.0-dev-bin)");
    assert!(status.success(), "glib-compile-resources failed: {status}");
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
