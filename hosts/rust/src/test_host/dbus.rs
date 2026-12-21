// Private D-Bus session and scripted objects for JS tests (`lunebar --test`).
use std::cell::RefCell;
use std::collections::HashMap;
use std::rc::Rc;

use gtk::gio;

use crate::bridge::Bridge;
use crate::bridge::bindings::HostFuture;
use crate::fakes::bus::{self as fake_bus, FakeService, PrivateBus};
use crate::fakes::object::FakeObject;
use crate::value::{HostError, Value};

/// The private bus while `dbus_service` runs: its service, the connection it serves on, and the
/// scripted objects by path.
struct Running {
    service: Rc<FakeService>,
    server: gio::DBusConnection,
    objects: RefCell<HashMap<String, FakeObject>>,
    _bus: PrivateBus,
}

#[derive(Default)]
pub(super) struct FakeBus {
    running: Rc<RefCell<Option<Running>>>,
}

impl FakeBus {
    fn service(&self) -> Result<Rc<FakeService>, HostError> {
        self.running
            .borrow()
            .as_ref()
            .map(|r| r.service.clone())
            .ok_or_else(|| HostError::failed("no service"))
    }

    fn with_object(
        &self,
        path: &str,
        f: impl FnOnce(&FakeObject) -> Result<Value, HostError>,
    ) -> Result<Value, HostError> {
        let running = self.running.borrow();
        let r = running.as_ref().ok_or_else(|| HostError::failed("no service"))?;
        let objects = r.objects.borrow();
        f(objects.get(path).ok_or_else(|| HostError::failed("no object there"))?)
    }

    pub(super) fn start(&self, b: &Rc<Bridge>) -> Result<HostFuture<Value>, HostError> {
        let bus = PrivateBus::start().ok_or_else(|| HostError::failed("can't run dbus-daemon"))?;
        let (weak, running) = (Rc::downgrade(b), self.running.clone());
        Ok(Box::pin(async move {
            let (server, client) = (bus.connect().await?, bus.connect().await?);
            let service = Rc::new(FakeService::start(&server)?);
            weak.upgrade().ok_or_else(HostError::cancelled)?.buses().use_private(client);
            let objects = RefCell::default();
            running.replace(Some(Running { service, server, objects, _bus: bus }));
            let names = [
                ("name", fake_bus::NAME),
                ("path", fake_bus::PATH),
                ("manager", fake_bus::MANAGER_PATH),
            ];
            Ok(Value::object(names.map(|(k, v)| (k, Value::from(v)))))
        }))
    }

    pub(super) fn own(&self, owned: bool) -> Result<Value, HostError> {
        self.service()?.own_name(owned);
        Ok(Value::Null)
    }

    pub(super) fn count(&self, count: u32) -> Result<Value, HostError> {
        self.service()?.set_count(count);
        Ok(Value::Null)
    }

    pub(super) fn server(&self, name: &str) -> Result<Value, HostError> {
        self.service()?.set_server(name);
        Ok(Value::Null)
    }

    pub(super) fn object(&self, path: String, xml: &str) -> Result<Value, HostError> {
        let running = self.running.borrow();
        let r = running.as_ref().ok_or_else(|| HostError::failed("no service"))?;
        let object = FakeObject::start(&r.server, &path, xml)?;
        r.objects.borrow_mut().remove(&path);
        r.objects.borrow_mut().insert(path, object);
        Ok(Value::Null)
    }

    pub(super) fn reply(&self, path: &str, method: &str, text: &str) -> Result<Value, HostError> {
        self.with_object(path, |o| Ok(o.reply(method, text).map(|()| Value::Null)?))
    }

    pub(super) fn property(
        &self,
        path: &str,
        name: &str,
        text: &str,
        invalidate: bool,
    ) -> Result<Value, HostError> {
        self.with_object(path, |o| {
            Ok(o.set_property(name, text, invalidate).map(|()| Value::Null)?)
        })
    }

    pub(super) fn calls(&self, path: &str) -> Result<Value, HostError> {
        self.with_object(path, |o| Ok(Value::from(o.calls())))
    }
}
