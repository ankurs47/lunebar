// Guards for GLib ids: each removes what it holds when replaced or dropped, so an owner cleans up
// by dropping its fields.
mod handlers;
mod task;
mod tasks;
mod timer;

pub use handlers::Handlers;
pub use task::Task;
pub use tasks::Tasks;
pub use timer::Timer;
