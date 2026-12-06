// Power (services.md, `svc.power`): whether logind runs, and the CPU power profile from
// power-profiles-daemon, read and set through a backend. D-Bus is the real one; the fake is for
// `lunebar --test`.
mod daemons;
pub mod fake;
mod profiles;

use std::rc::Rc;

pub use daemons::Daemons;

/// What the daemons last told the backend. The profile's fields are kept while stopped, so a feed
/// that stops keeps its values (services.md, "Stopped is not empty").
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Snapshot {
    /// logind owns its name on the system bus.
    pub logind: bool,
    /// `None` without power-profiles-daemon.
    pub profile: Option<String>,
    /// Saver to performance; empty without the daemon.
    pub profiles: Vec<String>,
    /// Why performance is held back, if it is.
    pub degraded: Option<String>,
}

pub trait Backend {
    /// Called after each change to the snapshot.
    fn listen(&self, on_change: Rc<dyn Fn()>);

    /// Follows power-profiles-daemon while `follow` holds. logind's presence is always followed.
    fn follow(&self, follow: bool);

    fn snapshot(&self) -> Snapshot;

    /// Asks for `profile`; `done(ok)` once the daemon answered, or the request was given up.
    fn set_profile(&self, profile: &str, done: Box<dyn FnOnce(bool)>);
}
