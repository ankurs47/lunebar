// Host functions for the built-in services (api.md, "Services in JS"): service.js opens a
// service once per runtime and wraps it from its table; changes arrive on the callback.
use std::rc::Weak;

use super::{Bridge, Handle, add};
use crate::engine::{Delivery, Host, HostError, Value};
use crate::services::Service;
use crate::services::feeds::Feeds;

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
    // service_call_async(name, method, args, token, callback): an async method; its result
    // reaches `callback` as `ok` or `err` once the operation finishes, or never when `token` is
    // cancelled first.
    add(host, weak, "service_call_async", |b, args| {
        let service = service(b, &args.string(0)?)?;
        let Value::Array(call_args) = args.get(2) else {
            return Err(HostError::invalid("service_call_async: the arguments as a list"));
        };
        let call = service.call_async(&args.string(1)?, call_args);
        b.spawn_call(args.u32(4)?, args.u32(3)?, call);
        Ok(Value::Null)
    });
    // service_acquire(name, feed): a handle holding the feed running until it's freed.
    add(host, weak, "service_acquire", |b, args| {
        let feed = args.string(1)?;
        let lease = feeds(b, &args.string(0)?)?
            .acquire(&feed)
            .ok_or_else(|| HostError::invalid(format!("no feed '{feed}'")))?;
        Ok(b.handles.insert(Handle::Lease(lease)).into())
    });
    // service_touch(name, feed): runs the feed for one linger period, for a read outside any
    // computation.
    add(host, weak, "service_touch", |b, args| {
        feeds(b, &args.string(0)?)?.touch(&args.string(1)?);
        Ok(Value::Null)
    });
    // service_write(name, list, id, field, value): `list` and `id` null for the service's own
    // fields.
    add(host, weak, "service_write", |b, args| {
        let list = args.opt_string(1)?;
        service(b, &args.string(0)?)?.write(
            list.as_deref(),
            args.get(2),
            &args.string(3)?,
            args.get(4),
        )?;
        Ok(Value::Null)
    });
    // service_configure(name, options): `services.<name>` from the config.
    add(host, weak, "service_configure", |b, args| {
        b.options.services.configure(&args.string(0)?, args.get(1)).map_err(HostError::invalid)?;
        Ok(Value::Null)
    });
    add(host, weak, "caps", |b, _| Ok(b.options.services.compositor().caps().to_value()));
}

fn service(b: &Bridge, name: &str) -> Result<std::rc::Rc<dyn Service>, HostError> {
    b.options.services.get(name).ok_or_else(|| HostError::invalid(format!("no service '{name}'")))
}

fn feeds(b: &Bridge, name: &str) -> Result<std::rc::Rc<Feeds>, HostError> {
    service(b, name)?
        .feeds()
        .cloned()
        .ok_or_else(|| HostError::invalid(format!("'{name}' is always on; it has no feeds")))
}
