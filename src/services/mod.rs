// Built-in services (services.md) on a shared core (architecture.md, "Service base"): each has a
// field table, publishes its values, and pushes changes to the runtimes subscribed to it. One
// instance per process, kept across reloads. Feeds, linger and holds come with the first service
// that starts work on demand; the compositor is always on.
mod compositor;
mod list;
mod published;
mod table;

use std::rc::Rc;

pub use compositor::CompositorService;
pub use published::{Published, Subscription};

use crate::compositor::Compositor;
use crate::engine::{HostError, Value};
use crate::icons::apps::Apps;

pub trait Service {
    fn published(&self) -> &Rc<Published>;

    /// Runs the method `method` of the table (or an item method's target) with `args`.
    fn call(&self, method: &str, args: &[Value]) -> Result<Value, HostError>;
}

/// The process's services, by the name JS reaches them by (`svc.compositor`), and the installed
/// apps, which outlive runtimes too.
pub struct Services {
    compositor: Rc<CompositorService>,
    apps: Rc<Apps>,
}

impl Services {
    pub fn new(compositor: Rc<Compositor>) -> Rc<Self> {
        Rc::new(Self { compositor: CompositorService::new(compositor), apps: Apps::new() })
    }

    pub fn apps(&self) -> &Rc<Apps> {
        &self.apps
    }

    pub fn get(&self, name: &str) -> Option<Rc<dyn Service>> {
        match name {
            "compositor" => Some(self.compositor.clone()),
            _ => None,
        }
    }

    pub fn compositor(&self) -> &Rc<Compositor> {
        self.compositor.compositor()
    }
}
