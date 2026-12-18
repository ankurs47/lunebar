// `svc.power.stay_awake` (services.md): a 1×1 click-through overlay surface of its own holding a
// `zwp_idle_inhibit_v1` while wanted, so the session doesn't idle whatever covers the bars. The
// manager is bound on first use, on a queue of its own on GDK's connection. A surface the
// compositor closes (its output went) is replaced once an output is back, after a pause.
use std::cell::{Cell, RefCell};
use std::rc::{Rc, Weak};
use std::time::Duration;

use gdk_wayland::prelude::WaylandSurfaceExtManual;
use gtk::glib;
use gtk::prelude::*;
use gtk4_layer_shell::{Edge, KeyboardMode, Layer, LayerShell};
use wayland_client::protocol::wl_registry::WlRegistry;
use wayland_protocols::wp::idle_inhibit::zv1::client::zwp_idle_inhibit_manager_v1::ZwpIdleInhibitManagerV1;
use wayland_protocols::wp::idle_inhibit::zv1::client::zwp_idle_inhibitor_v1::ZwpIdleInhibitorV1;

use super::reopen::Reopen;
use crate::wayland::{self, Pump};

const MANAGER: &str = "zwp_idle_inhibit_manager_v1";

/// The pause before a closed surface is replaced.
const REOPEN_AFTER: Duration = Duration::from_secs(1);

/// The state the inhibitor's queue dispatches to; neither object has events.
struct Inhibiting;

crate::delegate_probe!(Inhibiting);
wayland_client::delegate_noop!(Inhibiting: ZwpIdleInhibitManagerV1);
wayland_client::delegate_noop!(Inhibiting: ZwpIdleInhibitorV1);

enum Binding {
    Unbound,
    Probing,
    Bound {
        pump: Pump<Inhibiting>,
        manager: ZwpIdleInhibitManagerV1,
        _registry: WlRegistry,
    },
    /// No Wayland display or no manager global: stay_awake can't be held.
    Missing,
}

/// The surface and the inhibitor on it.
struct Held {
    window: gtk::Window,
    inhibitor: ZwpIdleInhibitorV1,
}

pub struct Inhibitor {
    wanted: Cell<bool>,
    binding: RefCell<Binding>,
    held: RefCell<Option<Held>>,
    reopen: RefCell<Option<Reopen>>,
    on_change: Box<dyn Fn()>,
    weak: Weak<Inhibitor>,
}

impl super::StayAwake for Inhibitor {
    fn wanted(&self) -> bool {
        Inhibitor::wanted(self)
    }

    fn set(&self, on: bool) {
        Inhibitor::set(self, on);
    }
}

impl Inhibitor {
    /// `on_change` runs when `wanted()` changes other than by `set` (the manager is missing).
    pub fn new(on_change: impl Fn() + 'static) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            wanted: Cell::new(false),
            binding: RefCell::new(Binding::Unbound),
            held: RefCell::default(),
            reopen: RefCell::default(),
            on_change: Box::new(on_change),
            weak: weak.clone(),
        })
    }

    pub fn wanted(&self) -> bool {
        self.wanted.get()
    }

    pub fn set(&self, on: bool) {
        self.wanted.set(on);
        if !on {
            return self.release();
        }
        let (unbound, missing) = {
            let binding = self.binding.borrow();
            (matches!(*binding, Binding::Unbound), matches!(*binding, Binding::Missing))
        };
        if missing {
            self.wanted.set(false);
            return (self.on_change)();
        }
        if unbound { self.bind() } else { self.hold() }
    }

    fn bind(&self) {
        let Some(connection) = gtk::gdk::Display::default().and_then(|d| wayland::connection(&d))
        else {
            return self.missing("not a Wayland display");
        };
        self.binding.replace(Binding::Probing);
        let pump = Pump::new(&connection, Inhibiting, |_| None::<()>, |()| {});
        let weak = self.weak.clone();
        glib::spawn_future_local(async move {
            let probed = wayland::probe(&pump).await;
            let Some(inhibitor) = weak.upgrade() else { return };
            match probed {
                Ok((registry, globals)) => match globals.find(MANAGER) {
                    Some(global) => inhibitor.bound(pump, &registry, global.name),
                    None => inhibitor.missing("the compositor has no idle inhibit"),
                },
                Err(e) => inhibitor.missing(&e),
            }
        });
    }

    fn bound(&self, pump: Pump<Inhibiting>, registry: &WlRegistry, name: u32) {
        let manager = pump.with(|_, handle| registry.bind(name, 1, handle, ()));
        let _registry = registry.clone();
        self.binding.replace(Binding::Bound { pump, manager, _registry });
        self.hold();
    }

    fn missing(&self, reason: &str) {
        log::warn!(target: "power", "can't keep the session awake: {reason}");
        self.binding.replace(Binding::Missing);
        if self.wanted.replace(false) {
            (self.on_change)();
        }
    }

    // Puts up the surface and inhibits on it, once the manager is bound.
    fn hold(&self) {
        let bound = matches!(*self.binding.borrow(), Binding::Bound { .. });
        if !bound || !self.wanted.get() || self.held.borrow().is_some() {
            return;
        }
        self.reopen.take();
        let window = self.surface();
        let Some(surface) = wl_surface(&window) else {
            window.destroy();
            return self.missing("the surface isn't a Wayland one");
        };
        let binding = self.binding.borrow();
        let Binding::Bound { pump, manager, .. } = &*binding else { return };
        let inhibitor = pump.with(|_, handle| manager.create_inhibitor(&surface, handle, ()));
        self.held.replace(Some(Held { window, inhibitor }));
    }

    fn release(&self) {
        self.reopen.take();
        if let Some(Held { window, inhibitor }) = self.held.take() {
            inhibitor.destroy();
            window.destroy();
        }
    }

    fn surface(&self) -> gtk::Window {
        let window = gtk::Window::new();
        window.init_layer_shell();
        window.set_namespace(Some("lunebar-stay-awake"));
        window.set_layer(Layer::Overlay);
        window.set_keyboard_mode(KeyboardMode::None);
        window.set_respect_close(true);
        window.set_anchor(Edge::Top, true);
        window.set_anchor(Edge::Left, true);
        window.set_exclusive_zone(-1);
        window.set_default_size(1, 1);
        window.add_css_class("stay_awake");
        window.connect_close_request(self.on_closed());
        window.present();
        if let Some(surface) = window.surface() {
            surface.set_input_region(Some(&gtk::cairo::Region::create()));
        }
        window
    }

    // The compositor closed the surface: drop it, and put up another once an output is there and
    // after a pause, so a surface that is closed at once can't spin the main loop.
    fn on_closed(&self) -> impl Fn(&gtk::Window) -> glib::Propagation + 'static {
        let weak = self.weak.clone();
        move |_| {
            if let Some(inhibitor) = weak.upgrade() {
                inhibitor.release();
                inhibitor.hold_again();
            }
            glib::Propagation::Stop
        }
    }

    fn hold_again(&self) {
        let Some(display) = gtk::gdk::Display::default() else { return };
        if !self.wanted.get() {
            return;
        }
        let weak = self.weak.clone();
        let reopen = Reopen::after_output(&display.monitors(), REOPEN_AFTER, move || {
            if let Some(inhibitor) = weak.upgrade() {
                inhibitor.hold();
            }
        });
        self.reopen.replace(Some(reopen));
    }
}

impl Drop for Inhibitor {
    fn drop(&mut self) {
        self.release();
    }
}

fn wl_surface(window: &gtk::Window) -> Option<wayland_client::protocol::wl_surface::WlSurface> {
    window.surface()?.downcast_ref::<gdk_wayland::WaylandSurface>()?.wl_surface()
}
