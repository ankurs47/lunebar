// The JS engine behind one trait (architecture.md, "The JS engine"). Only `quickjs/` knows the
// engine; everything else sees `JsEngine`, plain `Value`s and `Host`, which carries the host
// functions, the re-entry queue and the module loader every engine implementation shares.
mod modules;
mod quickjs;
#[cfg(test)]
mod tests;

use std::cell::{Cell, RefCell};
use std::collections::VecDeque;
use std::fmt;
use std::rc::Rc;
use std::time::Duration;

pub use modules::{ModuleLoader, normalize};
pub use quickjs::QuickJs;

use crate::value::{Args, HostError, Value};

/// The engine Lunebar runs.
pub type Engine = QuickJs;

/// How long one entry into JS may run before it's interrupted (diagnostics.md).
pub const ENTRY_LIMIT: Duration = Duration::from_secs(5);

pub type HostFn = Box<dyn Fn(Args) -> Result<Value, HostError>>;

/// A call into JS's `dispatch(id, kind, payload)`: a callback the JS layer registered, by id.
#[derive(Clone, Debug, PartialEq)]
pub struct Delivery {
    pub callback: u32,
    pub kind: &'static str,
    pub payload: Value,
}

impl Delivery {
    pub fn new(callback: u32, kind: &'static str, payload: impl Into<Value>) -> Self {
        Self { callback, kind, payload: payload.into() }
    }
}

/// An exception from JS, taken apart at the boundary.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct JsError {
    pub name: String,
    pub message: String,
    pub stack: String,
    /// The top frame's file (a module name) and line, when the error has one.
    pub file: Option<String>,
    pub line: u32,
}

impl JsError {
    pub fn plain(message: impl Into<String>) -> Self {
        Self { name: "Error".into(), message: message.into(), ..Self::default() }
    }
}

impl fmt::Display for JsError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "{}: {}", self.name, self.message)?;
        if !self.stack.is_empty() {
            write!(f, "\n{}", self.stack.trim_end())?;
        }
        Ok(())
    }
}

/// What went wrong in JS that no caller could catch.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Uncaught {
    /// A callback Rust dispatched threw.
    Callback,
    /// A promise job threw.
    Job,
    /// A promise nobody handled rejected.
    Rejection,
}

/// What an engine is given: the host functions, the module loader and where uncaught errors go.
pub struct Host {
    functions: RefCell<Vec<(&'static str, Rc<HostFn>)>>,
    queue: RefCell<VecDeque<Delivery>>,
    running: Cell<bool>,
    pub modules: ModuleLoader,
    report: Box<dyn Fn(Uncaught, JsError)>,
}

impl Host {
    pub fn new(modules: ModuleLoader, report: impl Fn(Uncaught, JsError) + 'static) -> Self {
        Self {
            functions: RefCell::new(Vec::new()),
            queue: RefCell::new(VecDeque::new()),
            running: Cell::new(false),
            modules,
            report: Box::new(report),
        }
    }

    /// Adds a host function, installed as `__host.<name>` when the engine starts.
    pub fn add(&self, name: &'static str, f: impl Fn(Args) -> Result<Value, HostError> + 'static) {
        self.functions.borrow_mut().push((name, Rc::new(Box::new(f))));
    }

    /// Hands the host functions to the engine, which installs them and so owns what they capture:
    /// they drop with the engine, not with the host. Empty after the first call.
    pub fn take_functions(&self) -> Vec<(&'static str, Rc<HostFn>)> {
        std::mem::take(&mut *self.functions.borrow_mut())
    }

    /// Whether JS is running now: a delivery must then be queued, not dispatched.
    pub fn is_running(&self) -> bool {
        self.running.get()
    }

    pub fn set_running(&self, running: bool) {
        self.running.set(running);
    }

    /// Queues a delivery that arrived while JS was running; it runs before the host call returns.
    pub fn queue(&self, delivery: Delivery) {
        self.queue.borrow_mut().push_back(delivery);
    }

    pub fn next_queued(&self) -> Option<Delivery> {
        self.queue.borrow_mut().pop_front()
    }

    pub fn clear_queue(&self) {
        self.queue.borrow_mut().clear();
    }

    pub fn report(&self, what: Uncaught, error: JsError) {
        (self.report)(what, error);
    }
}

/// The engine's memory by kind (`lunebar msg heap`).
#[allow(dead_code)]
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct MemoryUsage {
    pub bytes: i64,
    pub objects: i64,
    pub strings: i64,
    pub functions: i64,
    pub shapes: i64,
    pub atoms: i64,
}

/// One JS runtime. Every entry (`import`, `dispatch`) runs promise jobs and queued deliveries
/// until none are left, and is interrupted after `ENTRY_LIMIT`.
pub trait JsEngine: Sized {
    fn new(host: Rc<Host>) -> Result<Self, JsError>;

    /// Imports a module. Its top-level awaits may still be pending when this returns; a module
    /// that fails to load or throws is an error.
    fn import(&self, specifier: &str) -> Result<(), JsError>;

    /// Calls the dispatch function the JS layer saved; what it throws is reported, not returned.
    fn dispatch(&self, delivery: Delivery);

    #[allow(dead_code)]
    fn memory(&self) -> MemoryUsage;

    /// Frees the dispatch function; the engine is dropped after this.
    fn shutdown(&self);
}
