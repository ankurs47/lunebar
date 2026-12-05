// Host functions for the built-in services (api.md, "Services in JS"): service.js opens a
// service once per runtime and wraps it from its table; changes arrive on the callback.
use std::rc::Weak;

use super::{Bridge, Handle, add};
use crate::engine::{Delivery, Host, HostError, Value};
use crate::services::Service;

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    // service_open(name, callback): { handle, table, values }; each snapshot's changes go to
    // `callback` as one `update`, `{ lists, values }`, until `handle` is freed.
    add(host, weak, "service_open", |b, args| {
        let service = service(b, &args.string(0)?)?;
        let callback = args.u32(1)?;
        let bridge = std::rc::Rc::downgrade(b);
        let published = service.published();
        let subscription = published.subscribe(move |update| {
            if let Some(b) = bridge.upgrade() {
                b.deliver(Delivery::new(callback, "update", update));
            }
        });
        let handle = b.handles.insert(Handle::Subscription(subscription));
        Ok(Value::object([
            ("handle", handle.into()),
            ("table", published.table().to_value()),
            ("values", published.values()),
        ]))
    });
    // service_call(name, method, args)
    add(host, weak, "service_call", |b, args| {
        let service = service(b, &args.string(0)?)?;
        let Value::Array(call_args) = args.get(2) else {
            return Err(HostError::invalid("service_call: the arguments as a list"));
        };
        service.call(&args.string(1)?, call_args)
    });
    add(host, weak, "caps", |b, _| Ok(b.options.services.compositor().caps().to_value()));
}

fn service(b: &Bridge, name: &str) -> Result<std::rc::Rc<dyn Service>, HostError> {
    b.options.services.get(name).ok_or_else(|| HostError::invalid(format!("no service '{name}'")))
}
