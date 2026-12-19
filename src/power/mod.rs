// Power (services.md, `svc.power`): whether logind runs, what it allows and its session and system
// actions, the CPU power profile from power-profiles-daemon, and keeping the session awake, read
// and set through a backend; and resumes from suspend, for polls.
// D-Bus and Wayland are the real one; the fake is for `lunebar --test`.
mod daemons;
pub mod fake;
mod inhibitor;
pub(crate) mod logind;
mod profiles;
mod reopen;
mod resumes;

pub use daemons::Daemons;
pub use inhibitor::Inhibitor;
pub use profiles::KNOWN_PROFILES;
pub use resumes::Resumes;

use futures_util::future::LocalBoxFuture;

use crate::source::Source;

/// What the daemons last told the backend. The fields are kept while stopped, so a feed that stops
/// keeps its values (services.md, "Stopped is not empty").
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
    pub can: Can,
    /// The session is kept from idling (an idle inhibitor is held, or about to be).
    pub stay_awake: bool,
}

/// The system actions logind lets the user take, asked when the feed starts.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Can {
    pub suspend: bool,
    pub hibernate: bool,
    pub reboot: bool,
    pub power_off: bool,
}

/// A session or system action, through logind.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Action {
    Lock,
    Suspend,
    Hibernate,
    Reboot,
    PowerOff,
}

/// How an action ended: `Err` carries a reason a person can read.
pub type Outcome = LocalBoxFuture<'static, Result<(), String>>;

/// Follows power-profiles-daemon and logind's permissions while its `Follow` holds. logind's
/// presence is always followed.
pub trait Backend: Source<Snapshot = Snapshot, Follow = bool> {
    /// Asks for `profile`; `done(ok)` once the daemon answered, or the request was given up.
    fn set_profile(&self, profile: &str, done: Box<dyn FnOnce(bool)>);

    /// Holds or releases the idle inhibitor, whether followed or not.
    fn stay_awake(&self, on: bool);

    fn act(&self, action: Action) -> Outcome;
}

/// What keeps the session from idling: the Wayland `Inhibitor` for the bar, a fake in tests. Where
/// it is made, it is given a callback to run when `wanted()` changes other than through `set`.
pub trait StayAwake {
    /// Whether the session is to be kept awake (`set(true)` and the holder is there).
    fn wanted(&self) -> bool;

    /// Holds the session awake, or lets it idle.
    fn set(&self, on: bool);
}
