// What a handle holds (handles.rs): each resource a runtime starts, which stops when dropped. The
// types that stop themselves are listed with their kind; the rest are guards here, so freeing a
// handle is dropping it and nothing else has to know how each kind stops.
use gtk::prelude::*;
use gtk::{gio, glib};

use super::handles::Resource;
use crate::host::dbus::objects::Objects;
use crate::host::dbus::proxy::Proxy;
use crate::host::files::FileWatch;
use crate::host::net::websocket::WebSocket;
use crate::platform::dbus::NameWatch;
use crate::platform::dbus::logind::Resumes;
use crate::platform::io::streams::Stream;
use crate::services::core::feeds::Lease;
use crate::services::core::published::Subscription;

impl Resource for FileWatch {
    const KIND: &'static str = "watches";
}
impl Resource for Stream {
    const KIND: &'static str = "streams";
}
impl Resource for WebSocket {
    const KIND: &'static str = "websockets";
}
impl Resource for Proxy {
    const KIND: &'static str = "dbus";
}
impl Resource for Objects {
    const KIND: &'static str = "dbus";
}
impl Resource for NameWatch {
    const KIND: &'static str = "dbus";
}
impl Resource for Resumes {
    const KIND: &'static str = "dbus";
}
impl Resource for Subscription {
    const KIND: &'static str = "subscriptions";
}
impl Resource for Lease {
    const KIND: &'static str = "leases";
}
impl Resource for super::ipc::Registration {
    const KIND: &'static str = "ipc";
}

/// A timer or idle source; dropping it removes it unless it already fired.
pub struct Timer(Option<glib::SourceId>);

impl Timer {
    pub fn new(source: glib::SourceId) -> Self {
        Self(Some(source))
    }
}

impl Resource for Timer {
    const KIND: &'static str = "timers";

    // It fired: nothing is left to remove.
    fn finish(&mut self) {
        self.0 = None;
    }
}

impl Drop for Timer {
    fn drop(&mut self) {
        let source = self.0.take();
        if let Some(source) =
            source.and_then(|id| glib::MainContext::default().find_source_by_id(&id))
        {
            source.destroy();
        }
    }
}

/// A cancel token: dropping it cancels the calls that took it.
pub struct Token(pub gio::Cancellable);

impl Resource for Token {
    const KIND: &'static str = "tokens";
}

impl Drop for Token {
    fn drop(&mut self) {
        self.0.cancel();
    }
}

/// An async host call in flight; dropping it drops the call.
pub struct Task(Option<glib::JoinHandle<()>>);

impl Task {
    pub fn new(task: glib::JoinHandle<()>) -> Self {
        Self(Some(task))
    }
}

impl Resource for Task {
    const KIND: &'static str = "tasks";

    // It's done, and may be the task running this: dropped without aborting.
    fn finish(&mut self) {
        self.0 = None;
    }
}

impl Drop for Task {
    fn drop(&mut self) {
        if let Some(task) = self.0.take() {
            task.abort();
        }
    }
}

/// An asynchronous subscription while it is opening; dropping it cancels the open and aborts its
/// task, while finishing disarms it so the opened resource can replace it in the handle table.
pub struct Opening {
    cancel: Option<gio::Cancellable>,
    task: Option<glib::JoinHandle<()>>,
}

impl Opening {
    pub fn new(cancel: gio::Cancellable, task: glib::JoinHandle<()>) -> Self {
        Self { cancel: Some(cancel), task: Some(task) }
    }
}

impl Resource for Opening {
    const KIND: &'static str = "tasks";

    fn finish(&mut self) {
        self.cancel = None;
        self.task = None;
    }
}

impl Drop for Opening {
    fn drop(&mut self) {
        if let Some(cancel) = self.cancel.take() {
            cancel.cancel();
        }
        if let Some(task) = self.task.take() {
            task.abort();
        }
    }
}

/// A widget JS built; dropping it takes it out of its parent, so it leaves with its owner.
pub struct Widget(pub gtk::Widget);

impl Resource for Widget {
    const KIND: &'static str = "widgets";
}

impl Drop for Widget {
    fn drop(&mut self) {
        match self.0.downcast_ref::<gtk::Window>() {
            Some(window) => window.destroy(),
            None => super::ui::unparent(&self.0),
        }
    }
}

/// A signal connection; dropping it disconnects.
pub struct Signal(Option<(glib::Object, glib::SignalHandlerId)>);

impl Signal {
    pub fn new(object: glib::Object, id: glib::SignalHandlerId) -> Self {
        Self(Some((object, id)))
    }
}

impl Resource for Signal {
    const KIND: &'static str = "handlers";
}

impl Drop for Signal {
    fn drop(&mut self) {
        if let Some((object, id)) = self.0.take() {
            object.disconnect(id);
        }
    }
}

/// An event controller on a widget; dropping it removes it.
pub struct Controller(pub gtk::Widget, pub gtk::EventController);

impl Resource for Controller {
    const KIND: &'static str = "handlers";
}

impl Drop for Controller {
    fn drop(&mut self) {
        self.0.remove_controller(&self.1);
    }
}
