// Fakes that stand in for the outside world: a private D-Bus daemon with services on it, objects
// that answer D-Bus calls, and a local HTTP/WebSocket server. Unit tests use them (through
// `testing`), and so does `lunebar --test`'s JS harness (bridge/testing.rs).
pub mod bus;
pub mod object;
pub mod server;
