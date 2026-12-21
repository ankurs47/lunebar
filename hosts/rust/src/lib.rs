// Lunebar: a Wayland status bar, GTK4 with embedded JavaScript (docs/design/architecture.md).
pub(crate) mod app;
pub(crate) mod bridge;
pub mod cli;
pub(crate) mod engine;
pub(crate) mod fakes;
pub(crate) mod host;
pub(crate) mod ipc;
pub(crate) mod platform;
pub(crate) mod services;
pub(crate) mod test_host;
#[cfg(test)]
pub(crate) mod testing;
pub(crate) mod ui;
pub(crate) mod value;

// Narrow re-exports used by the integration test `tests/styles.rs`.
pub use app::styles::stylesheet;
pub use cli::headless;
pub use ui::icons::glyph;

/// Files compiled into the binary: `js/` by path (`lunebar/index.js`), `data/` as `data/...`.
pub mod embedded {
    include!(concat!(env!("OUT_DIR"), "/embedded.rs"));
}

/// An embedded file by its name in `embedded::FILES`: the name as stored, and the text.
pub(crate) fn embedded_file(name: &str) -> Option<(&'static str, &'static str)> {
    embedded::FILES.iter().find(|(path, _)| *path == name).copied()
}
