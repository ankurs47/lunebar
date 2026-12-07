// The socket `lunebar msg` talks to the running bar over (ipc.md, "Socket and protocol"), the lock
// that keeps one bar per Wayland display, and the client side of `lunebar msg`.
pub mod client;
pub mod commands;
pub mod instance;
pub mod lock;
pub mod paths;
pub mod protocol;
pub mod server;

pub use paths::Paths;
pub use protocol::{Reply, Request};
