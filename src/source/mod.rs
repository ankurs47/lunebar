// What every service backend is (architecture.md, "Service base"): a snapshot of what its daemon
// last said, a listener called after each change, and how much of the daemon to follow. Each
// domain's `Backend` extends it with its requests.
mod fake;
mod notifier;
mod ready_gate;
mod state;

use std::rc::Rc;

use futures_util::future::LocalBoxFuture;

pub use fake::FakeSource;
pub use notifier::Notifier;
pub use ready_gate::ReadyGate;
pub use state::State;

/// A write a backend makes: it ends once the daemon has answered, `Err` saying why it refused.
/// Dropping it before then abandons the wait, not the write.
pub type Write = LocalBoxFuture<'static, Result<(), String>>;

pub trait Source {
    /// Kept while stopped, so a feed that stops keeps its values.
    type Snapshot: Default;
    /// How much to follow; the default follows nothing.
    type Follow: Default;

    /// Called after each change to the snapshot.
    fn listen(&self, on_change: Rc<dyn Fn()>);

    /// Follows what `follow` says; stops, keeping the snapshot, when it says nothing.
    fn follow(&self, _follow: Self::Follow) {}

    fn snapshot(&self) -> Self::Snapshot;
}
