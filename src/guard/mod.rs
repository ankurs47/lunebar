// Guards for GLib ids: each removes what it holds when replaced or dropped, so an owner cleans up
// by dropping its fields.
mod timer;

pub use timer::Timer;
