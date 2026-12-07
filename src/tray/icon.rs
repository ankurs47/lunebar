// A tray item's icon as `Item::icon` holds it: a theme name, or a file. Apps give a theme name, a
// name to look up in a folder of their own (`IconThemePath`), an absolute path, or only pixels;
// some give a theme name the theme doesn't have, with pixels beside it. Pixels are written out as
// PNG files named after their content, so an unchanged icon keeps its path.
use std::hash::{Hash, Hasher};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};

use gtk::gdk::prelude::*;
use gtk::{gdk, glib};

/// One ARGB32 image, big-endian (SNI's pixmaps).
#[derive(Clone, Debug, PartialEq)]
pub struct Pixmap {
    pub width: u32,
    pub height: u32,
    pub argb: Vec<u8>,
}

/// What an item says its icon is.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Source {
    pub name: Option<String>,
    pub theme_path: Option<String>,
    pub pixmaps: Vec<Pixmap>,
}

/// The pixmap picked is the smallest at least this big, else the biggest: a bar icon at scale 2.
const WANTED: u32 = 48;

/// How deep an app's icon folder is searched (`hicolor/48x48/apps/name.png`).
const SEARCH_DEPTH: usize = 4;

/// The folder the PNG files go to.
pub fn folder() -> PathBuf {
    glib::user_runtime_dir().join("lunebar").join("tray")
}

/// The icon `source` resolves to. `in_theme` says whether the theme has its name, asked on the
/// main thread beforehand. Blocking: it searches folders and writes files, so it runs on the pool.
pub fn resolve(source: &Source, in_theme: bool, folder: &Path) -> Option<String> {
    if let Some(name) = &source.name {
        if name.starts_with('/') {
            return Some(name.clone());
        }
        let own = source.theme_path.as_deref().and_then(|dir| find(Path::new(dir), name, 0));
        if let Some(file) = own {
            return Some(file.to_string_lossy().into_owned());
        }
        if in_theme || source.pixmaps.is_empty() {
            return Some(name.clone());
        }
    }
    let file = write_png(best(&source.pixmaps)?, folder);
    file.map(|f| f.to_string_lossy().into_owned())
}

/// `name.png`, `.svg` or `.xpm` (or `name` itself when it has an extension) under `dir`.
fn find(dir: &Path, name: &str, depth: usize) -> Option<PathBuf> {
    let names =
        [name.to_owned(), format!("{name}.png"), format!("{name}.svg"), format!("{name}.xpm")];
    let here = names.iter().map(|n| dir.join(n)).find(|p| p.is_file());
    if here.is_some() || depth >= SEARCH_DEPTH {
        return here;
    }
    let mut dirs: Vec<PathBuf> = std::fs::read_dir(dir)
        .ok()?
        .filter_map(|e| e.ok().map(|e| e.path()))
        .filter(|p| p.is_dir())
        .collect();
    // Bigger sizes sort later by name ("16x16" < "48x48"), and `scalable` last: prefer those.
    dirs.sort();
    dirs.iter().rev().find_map(|d| find(d, name, depth + 1))
}

/// The smallest pixmap at least `WANTED` pixels wide, else the widest.
pub fn best(pixmaps: &[Pixmap]) -> Option<&Pixmap> {
    let big_enough = pixmaps.iter().filter(|p| p.width >= WANTED).min_by_key(|p| p.width);
    big_enough.or_else(|| pixmaps.iter().max_by_key(|p| p.width))
}

/// Writes `p` as a PNG named after its pixels, unless it's there already; its path.
fn write_png(p: &Pixmap, folder: &Path) -> Option<PathBuf> {
    let file = folder.join(format!("{:016x}.png", content_hash(&p.argb, p.width)));
    if file.is_file() {
        return Some(file);
    }
    // SNI's byte order is GDK's A8r8g8b8: unpremultiplied ARGB, byte by byte.
    let texture = gdk::MemoryTexture::new(
        i32::try_from(p.width).ok()?,
        i32::try_from(p.height).ok()?,
        gdk::MemoryFormat::A8r8g8b8,
        &glib::Bytes::from(&p.argb[..]),
        p.width as usize * 4,
    );
    write_file(&file, &texture.save_to_png_bytes())
}

/// Writes PNG bytes an app sent (a menu entry's `icon-data`) the same way.
pub fn write_png_data(data: &[u8], folder: &Path) -> Option<String> {
    let file = folder.join(format!("{:016x}.png", content_hash(data, 0)));
    let written = if file.is_file() { Some(file) } else { write_file(&file, data) };
    written.map(|f| f.to_string_lossy().into_owned())
}

// Written beside it under a name of its own, then renamed into place: two pool jobs may write the
// same icon at once, and a half-written file must never pass for a cached one.
fn write_file(file: &Path, data: &[u8]) -> Option<PathBuf> {
    static NEXT: AtomicU64 = AtomicU64::new(0);
    let n = NEXT.fetch_add(1, Ordering::Relaxed);
    let temp = file.with_extension(format!("{}-{n}.tmp", std::process::id()));
    let written = file
        .parent()
        .map_or(Ok(()), std::fs::create_dir_all)
        .and_then(|()| std::fs::write(&temp, data))
        .and_then(|()| std::fs::rename(&temp, file));
    match written {
        Ok(()) => Some(file.to_owned()),
        Err(e) => {
            let _ = std::fs::remove_file(&temp);
            log::warn!(target: "tray", "can't write the icon {}: {e}", file.display());
            None
        }
    }
}

fn content_hash(data: &[u8], width: u32) -> u64 {
    let mut hasher = std::collections::hash_map::DefaultHasher::new();
    (data, width).hash(&mut hasher);
    hasher.finish()
}

/// Removes the PNG files (and any half-written ones) an earlier run left.
pub fn clear(folder: &Path) {
    let Ok(entries) = std::fs::read_dir(folder) else { return };
    for path in entries.filter_map(|e| e.ok().map(|e| e.path())) {
        if path.extension().is_some_and(|e| e == "png" || e == "tmp") {
            let _ = std::fs::remove_file(path);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::TempDir;

    fn pixmap(size: u32) -> Pixmap {
        Pixmap { width: size, height: size, argb: vec![0xff; (size * size * 4) as usize] }
    }

    #[test]
    fn the_smallest_big_enough_pixmap_is_picked_else_the_biggest() {
        let list = [pixmap(16), pixmap(64), pixmap(48), pixmap(128)];
        assert_eq!(best(&list).map(|p| p.width), Some(48));
        assert_eq!(best(&[pixmap(16), pixmap(22)]).map(|p| p.width), Some(22));
        assert_eq!(best(&[]), None);
    }

    #[test]
    fn names_resolve_through_the_apps_folder_then_the_theme_then_pixels() {
        let dir = TempDir::new();
        let own = dir.path().join("hicolor/48x48/apps");
        std::fs::create_dir_all(&own).expect("a folder");
        std::fs::write(own.join("discord.png"), b"png").expect("a file");
        let out = dir.path().join("out");
        let source = |name: &str, pixmaps: Vec<Pixmap>| Source {
            name: Some(name.into()),
            theme_path: Some(dir.path().to_string_lossy().into_owned()),
            pixmaps,
        };
        let found = resolve(&source("discord", vec![]), false, &out).expect("found");
        assert!(found.ends_with("hicolor/48x48/apps/discord.png"), "{found}");
        assert_eq!(
            resolve(&source("firefox", vec![pixmap(2)]), true, &out).as_deref(),
            Some("firefox")
        );
        assert_eq!(resolve(&source("missing", vec![]), false, &out).as_deref(), Some("missing"));
        assert_eq!(
            resolve(&source("/abs/icon.png", vec![]), false, &out).as_deref(),
            Some("/abs/icon.png")
        );
    }

    #[test]
    fn pixels_are_written_once_named_after_their_content() {
        let dir = TempDir::new();
        let source = Source { pixmaps: vec![pixmap(2)], ..Source::default() };
        let first = resolve(&source, false, dir.path()).expect("written");
        assert!(first.ends_with(".png") && Path::new(&first).is_file());
        assert_eq!(resolve(&source, false, dir.path()), Some(first.clone()));
        let other = Source { pixmaps: vec![pixmap(3)], ..Source::default() };
        assert_ne!(resolve(&other, false, dir.path()), Some(first));
        let names: Vec<_> = std::fs::read_dir(dir.path()).expect("the folder").flatten().collect();
        assert!(
            names.iter().all(|e| e.path().extension().is_some_and(|x| x == "png")),
            "no temp files"
        );
        clear(dir.path());
        assert_eq!(std::fs::read_dir(dir.path()).expect("the folder").count(), 0);
    }
}
