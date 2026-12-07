// `bar.ipc.on(name, fn)` (ipc.md, "Custom commands"): the handlers a runtime registered, by name,
// and the `lunebar msg call` requests waiting for their answers. A request is delivered to the
// handler's callback as `call`, `{ request, args }`; JS answers with `ipc_reply`, within 10 s.
// Lunebar's own commands that JS answers (`open|close|toggle`) are a second table, out of `call`'s
// reach, answered the same way.
use std::cell::{Cell, RefCell};
use std::collections::{BTreeMap, HashMap};
use std::future::Future;
use std::rc::{Rc, Weak};
use std::time::Duration;

use futures_channel::oneshot;
use gtk::glib;

use super::{Bridge, Handle, add};
use crate::engine::{Delivery, Host, HostError, Value};

const ANSWER_TIMEOUT: Duration = Duration::from_secs(10);

type Answer = Result<Value, String>;

type Table = RefCell<BTreeMap<String, u32>>;

#[derive(Default)]
pub struct IpcHandlers {
    /// Each `bar.ipc.on` name's callback.
    names: Table,
    /// Each built-in command's callback.
    commands: Table,
    pending: RefCell<HashMap<u32, oneshot::Sender<Answer>>>,
    next_request: Cell<u32>,
}

/// Which table a registration is in.
#[derive(Clone, Copy)]
enum Kind {
    Handler,
    Command,
}

/// A handler's registration; dropping it (its owner went) frees the name.
pub struct Registration {
    handlers: Weak<IpcHandlers>,
    kind: Kind,
    name: String,
}

impl Drop for Registration {
    fn drop(&mut self) {
        if let Some(handlers) = self.handlers.upgrade() {
            handlers.table(self.kind).borrow_mut().remove(&self.name);
        }
    }
}

impl IpcHandlers {
    fn table(&self, kind: Kind) -> &Table {
        match kind {
            Kind::Handler => &self.names,
            Kind::Command => &self.commands,
        }
    }

    fn register(self: &Rc<Self>, name: &str, callback: u32) -> Result<Registration, HostError> {
        if !is_name(name) {
            return Err(HostError::invalid(format!(
                "bar.ipc.on: '{name}' isn't a name: use letters, digits and _ (snake_case)"
            )));
        }
        self.insert(Kind::Handler, name, callback)
    }

    fn insert(
        self: &Rc<Self>,
        kind: Kind,
        name: &str,
        callback: u32,
    ) -> Result<Registration, HostError> {
        let mut table = self.table(kind).borrow_mut();
        if table.contains_key(name) {
            return Err(HostError::invalid(format!("bar.ipc.on: '{name}' already has a handler")));
        }
        table.insert(name.to_owned(), callback);
        Ok(Registration { handlers: Rc::downgrade(self), kind, name: name.to_owned() })
    }

    pub fn names(&self) -> Vec<String> {
        self.names.borrow().keys().cloned().collect()
    }

    fn reply(&self, request: u32, answer: Answer) {
        if let Some(sender) = self.pending.borrow_mut().remove(&request) {
            let _ = sender.send(answer);
        }
    }

    /// Drops every waiting request: their callers get an error.
    pub fn abandon(&self) {
        self.pending.borrow_mut().clear();
    }
}

fn is_name(name: &str) -> bool {
    !name.is_empty()
        && name.chars().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || c == '_')
}

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    // ipc_on(name, callback): a handle holding `name` for `callback` until it's freed.
    add(host, weak, "ipc_on", |b, args| {
        let registration = b.ipc.register(&args.string(0)?, args.u32(1)?)?;
        Ok(b.handles.insert(Handle::Ipc(registration)).into())
    });
    // ipc_command(command, callback): as ipc_on, for one of lunebar's own commands.
    add(host, weak, "ipc_command", |b, args| {
        let registration = b.ipc.insert(Kind::Command, &args.string(0)?, args.u32(1)?)?;
        Ok(b.handles.insert(Handle::Ipc(registration)).into())
    });
    // ipc_reply(request, ok, value): the handler's answer; `value` is the error message when not ok.
    add(host, weak, "ipc_reply", |b, args| {
        let value = args.get(2).clone();
        let answer = if args.bool(1)? {
            Ok(value)
        } else {
            Err(value.as_str().map_or_else(|| "the handler failed".to_owned(), str::to_owned))
        };
        b.ipc.reply(args.u32(0)?, answer);
        Ok(Value::Null)
    });
}

impl Bridge {
    /// The names `bar.ipc.on` registered, sorted.
    pub fn ipc_names(&self) -> Vec<String> {
        self.ipc.names()
    }

    /// Runs the handler `name` with `args`; its answer, or why there was none.
    pub fn ipc_call(&self, name: &str, args: Vec<Value>) -> impl Future<Output = Answer> + use<> {
        let started = self.ipc.names.borrow().get(name).copied().map_or_else(
            || Err(no_handler(name, &self.ipc.names())),
            |callback| Ok(self.start_ipc_call(callback, args)),
        );
        self.ipc_answer(name, started)
    }

    /// Runs lunebar's own command `command`, which JS answers; its answer, or why there was none.
    pub fn ipc_command(
        &self,
        command: &str,
        args: Vec<Value>,
    ) -> impl Future<Output = Answer> + use<> {
        let started = self.ipc.commands.borrow().get(command).copied().map_or_else(
            || Err(format!("'{command}' has no answer in this config's runtime")),
            |callback| Ok(self.start_ipc_call(callback, args)),
        );
        self.ipc_answer(command, started)
    }

    // The answer to a started request, within the timeout.
    fn ipc_answer(
        &self,
        name: &str,
        started: Result<(u32, oneshot::Receiver<Answer>), String>,
    ) -> impl Future<Output = Answer> + use<> {
        let ipc = self.ipc.clone();
        let name = name.to_owned();
        async move {
            let (request, receiver) = started?;
            match glib::future_with_timeout(ANSWER_TIMEOUT, receiver).await {
                Ok(Ok(answer)) => answer,
                Ok(Err(_)) => Err(format!("'{name}' was dropped before it answered (a reload?)")),
                Err(_) => {
                    ipc.pending.borrow_mut().remove(&request);
                    Err(format!("'{name}' didn't answer within {} s", ANSWER_TIMEOUT.as_secs()))
                }
            }
        }
    }

    fn start_ipc_call(&self, callback: u32, args: Vec<Value>) -> (u32, oneshot::Receiver<Answer>) {
        let request = self.ipc.next_request.get().wrapping_add(1);
        self.ipc.next_request.set(request);
        let (sender, receiver) = oneshot::channel();
        self.ipc.pending.borrow_mut().insert(request, sender);
        let payload = Value::object([("request", request.into()), ("args", Value::Array(args))]);
        self.deliver(Delivery::new(callback, "call", payload));
        (request, receiver)
    }
}

fn no_handler(name: &str, known: &[String]) -> String {
    if known.is_empty() {
        format!("no handler named '{name}'; the config registers none (bar.ipc.on)")
    } else {
        format!("no handler named '{name}'; handlers: {}", known.join(", "))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names_are_snake_case() {
        assert!(is_name("theme") && is_name("vpn_2"));
        assert!(!is_name("") && !is_name("Theme") && !is_name("a-b") && !is_name("a b"));
    }

    #[test]
    fn one_handler_per_name_until_its_registration_goes() {
        let handlers = Rc::new(IpcHandlers::default());
        let first = handlers.register("theme", 1).unwrap();
        assert!(handlers.register("theme", 2).is_err());
        assert_eq!(handlers.names(), ["theme"]);
        drop(first);
        assert!(handlers.names().is_empty());
        assert!(handlers.register("theme", 2).is_ok());
    }

    #[test]
    fn an_unknown_name_lists_the_known_ones() {
        assert_eq!(
            no_handler("x", &["a".into(), "b".into()]),
            "no handler named 'x'; handlers: a, b"
        );
    }
}
