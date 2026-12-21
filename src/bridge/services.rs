// Host functions for the built-in services (api.md, "Services in JS"): service.js opens a
// service once per runtime and wraps it from its table; changes arrive on the callback.
use std::rc::{Rc, Weak};

use gtk::gio;

use super::bindings::{HostFuture, services as host_services};
use super::{Bridge, Events, Handle};
use crate::engine::{Host, HostError, Value};
use crate::services::Service;
use crate::services::feeds::Feeds;

pub(super) fn register(host: &Host, weak: &Weak<Bridge>) {
    host_services::register(host, weak, Rc::new(Handlers));
}

struct Handlers;

impl host_services::Handlers for Handlers {
    fn service_state(&self, b: &Rc<Bridge>, name: String) -> Result<Value, HostError> {
        let published = service(b, &name)?.published().clone();
        Ok(Value::object([("values", published.values()), ("ready", published.is_ready().into())]))
    }

    fn service_open(
        &self,
        b: &Rc<Bridge>,
        name: String,
        events: Events,
    ) -> Result<Handle, HostError> {
        let service = service(b, &name)?;
        Ok(Handle::new(service.published().subscribe(events.to("update"))))
    }

    fn service_call(
        &self,
        b: &Rc<Bridge>,
        name: String,
        method: String,
        args: &[Value],
    ) -> Result<Value, HostError> {
        service(b, &name)?.call(&method, args).map_err(crate::services::for_config)
    }

    fn service_call_async(
        &self,
        b: &Rc<Bridge>,
        name: String,
        method: String,
        args: &[Value],
        _: &gio::Cancellable,
    ) -> Result<HostFuture<Value>, HostError> {
        let call = service(b, &name)?.call_async(&method, args);
        Ok(Box::pin(async move { call.await.map_err(crate::services::for_config) }))
    }

    fn service_acquire(
        &self,
        b: &Rc<Bridge>,
        name: String,
        feed: String,
    ) -> Result<Value, HostError> {
        let lease = feeds(b, &name)?
            .acquire(&feed)
            .ok_or_else(|| HostError::invalid(format!("no feed '{feed}'")))?;
        Ok(b.handles.insert(Handle::new(lease)).into())
    }

    fn service_touch(
        &self,
        b: &Rc<Bridge>,
        name: String,
        feed: String,
    ) -> Result<Value, HostError> {
        feeds(b, &name)?.touch(&feed);
        Ok(Value::Null)
    }

    fn service_write(
        &self,
        b: &Rc<Bridge>,
        name: String,
        list: Option<String>,
        id: &Value,
        field: String,
        value: &Value,
    ) -> Result<Value, HostError> {
        service(b, &name)?
            .write(list.as_deref(), id, &field, value)
            .map_err(crate::services::for_config)?;
        Ok(Value::Null)
    }

    fn service_configure(
        &self,
        b: &Rc<Bridge>,
        name: String,
        options: &Value,
    ) -> Result<Value, HostError> {
        b.options.services.configure(&name, options).map_err(HostError::usage)?;
        Ok(Value::Null)
    }

    fn service_configure_all(&self, b: &Rc<Bridge>, services: &Value) -> Result<Value, HostError> {
        b.options.services.configure_all(services).map_err(HostError::usage)?;
        Ok(Value::Null)
    }

    fn caps(&self, b: &Rc<Bridge>) -> Result<Value, HostError> {
        Ok(b.options.services.compositor().caps().to_value())
    }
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
