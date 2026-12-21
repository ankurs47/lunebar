// OS and GLib foundation: timers, tasks, async I/O, D-Bus, Wayland protocols, logging and process
// environment. Nothing here depends on the JS engine, bridge, services or app.
pub(crate) mod dbus;
pub(crate) mod env;
pub(crate) mod guard;
pub(crate) mod io;
pub(crate) mod log;
pub(crate) mod wayland;
