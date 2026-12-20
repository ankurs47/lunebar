// Lunebar: a Wayland status bar, GTK4 with embedded JavaScript (docs/design/architecture.md).
pub mod app;
pub mod audio;
pub mod battery;
pub mod bluetooth;
pub mod bridge;
pub mod brightness;
pub mod cli;
pub mod compositor;
pub mod dbus;
pub mod engine;
pub mod fakes;
pub mod guard;
pub mod headless;
pub mod host;
pub mod icons;
pub mod init;
pub mod io;
pub mod ipc;
pub mod location;
pub mod log;
pub mod media;
pub mod network;
pub mod power;
pub mod sensors;
pub mod services;
pub mod source;
pub mod system;
#[cfg(test)]
pub mod testing;
pub mod tray;
pub mod wayland;
pub mod widgets;

/// Files compiled into the binary: `js/` by path (`lunebar/index.js`), `data/` as `data/...`.
pub mod embedded {
    include!(concat!(env!("OUT_DIR"), "/embedded.rs"));
}

/// An embedded file by its name in `embedded::FILES`: the name as stored, and the text.
pub fn embedded_file(name: &str) -> Option<(&'static str, &'static str)> {
    embedded::FILES.iter().find(|(path, _)| *path == name).copied()
}
