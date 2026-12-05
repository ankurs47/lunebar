// Lunebar: a Wayland status bar, GTK4 with embedded JavaScript (docs/design/architecture.md).
pub mod app;
pub mod bridge;
pub mod engine;
pub mod host;
pub mod log;
#[cfg(test)]
pub mod testing;

/// Files compiled into the binary: `js/` by path (`lunebar/index.js`), `data/` as `data/...`.
pub mod embedded {
    include!(concat!(env!("OUT_DIR"), "/embedded.rs"));
}

/// An embedded file by its name in `embedded::FILES`.
pub fn embedded_file(name: &str) -> Option<&'static str> {
    embedded::FILES.iter().find(|(path, _)| *path == name).map(|(_, text)| *text)
}
