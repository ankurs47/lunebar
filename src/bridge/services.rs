// Host functions for the built-in services (api.md, "Services in JS"): service.js opens a
// service once per runtime and wraps it from its table; changes arrive on the callback.
use std::rc::Weak;

use super::{Bridge, Handle, add, add_async, add_subscription};
use crate::engine::{Host, HostError, Value};
use crate::services::Service;
use crate::services::feeds::Feeds;

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    // service_state(name): `{ table, values, ready }`, what service.js builds the wrapper from;
    // until `ready`, its fields are pending.
    add(host, weak, "service_state", |b, args| {
        let service = service(b, &args.string(0)?)?;
        let published = service.published();
        Ok(Value::object([
            ("table", published.table().to_value()),
            ("values", published.values()),
            ("ready", published.is_ready().into()),
        ]))
    });
    // service_open(name): each snapshot's changes from now on, as one `update`, `{ lists, values }`.
    add_subscription(host, weak, "service_open", |b, args, events| {
        let service = service(b, &args.string(0)?)?;
        Ok(Handle::new(service.published().subscribe(events.to("update"))))
    });
    // service_call(name, method, args)
    add(host, weak, "service_call", |b, args| {
        let service = service(b, &args.string(0)?)?;
        service.call(&args.string(1)?, args.list(2)?).map_err(crate::services::for_config)
    });
    // service_call_async(name, method, args): an async method, answered once the operation
    // finishes.
    add_async(host, weak, "service_call_async", |b, args, _| {
        let call = service(b, &args.string(0)?)?.call_async(&args.string(1)?, args.list(2)?);
        Ok(async move { call.await.map_err(crate::services::for_config) })
    });
    // service_acquire(name, feed): a handle holding the feed running until it's freed.
    add(host, weak, "service_acquire", |b, args| {
        let feed = args.string(1)?;
        let lease = feeds(b, &args.string(0)?)?
            .acquire(&feed)
            .ok_or_else(|| HostError::invalid(format!("no feed '{feed}'")))?;
        Ok(b.handles.insert(Handle::new(lease)).into())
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
        service(b, &args.string(0)?)?
            .write(list.as_deref(), args.get(2), &args.string(3)?, args.get(4))
            .map_err(crate::services::for_config)?;
        Ok(Value::Null)
    });
    // service_configure(name, options): `services.<name>` from the config.
    add(host, weak, "service_configure", |b, args| {
        b.options.services.configure(&args.string(0)?, args.get(1)).map_err(HostError::usage)?;
        Ok(Value::Null)
    });
    // service_configure_all(services): the config's `services` for the built-in ones; those it
    // omits go back to their defaults.
    add(host, weak, "service_configure_all", |b, args| {
        b.options.services.configure_all(args.get(0)).map_err(HostError::usage)?;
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
