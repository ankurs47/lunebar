// The handle bridge: widgets, signal handlers and timers live in Rust tables keyed by u32; JS keeps
// its callbacks in its own table and Rust reaches them through one `dispatch(id, kind, payload)`.
// GTK closures capture only ids and a Weak<Bridge>, so no reference crosses the two heaps.
use std::cell::{Cell, RefCell};
use std::collections::{HashMap, VecDeque};
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::prelude::*;
use gtk::{gio, glib};
use rquickjs::{Context, Ctx, Function, Object, Persistent};

use crate::engine;
use crate::work;

struct Delivery {
    callback: u32,
    kind: &'static str,
    payload: Option<String>,
}

pub struct Bridge {
    context: RefCell<Option<Context>>,
    dispatch: RefCell<Option<Persistent<Function<'static>>>>,
    in_js: Cell<bool>,
    queued: RefCell<VecDeque<Delivery>>,
    widgets: RefCell<HashMap<u32, gtk::Widget>>,
    handlers: RefCell<HashMap<u32, (u32, glib::SignalHandlerId)>>,
    timers: RefCell<HashMap<u32, glib::SourceId>>,
    next_id: Cell<u32>,
    bars: Vec<gtk::Box>,
    quit: Box<dyn Fn(i32)>,
}

impl Bridge {
    pub fn new(context: Context, bars: Vec<gtk::Box>, quit: Box<dyn Fn(i32)>) -> Rc<Self> {
        let bridge = Rc::new(Self {
            context: RefCell::new(Some(context.clone())),
            dispatch: RefCell::new(None),
            in_js: Cell::new(false),
            queued: RefCell::new(VecDeque::new()),
            widgets: RefCell::new(HashMap::new()),
            handlers: RefCell::new(HashMap::new()),
            timers: RefCell::new(HashMap::new()),
            next_id: Cell::new(1),
            bars,
            quit,
        });
        let weak = Rc::downgrade(&bridge);
        bridge.enter(|ctx| {
            if let Err(e) = install(ctx, &weak) {
                engine::report(ctx, "installing __host", e);
            }
        });
        bridge
    }

    /// Runs `f` with the context, then the Promise jobs and queued deliveries it caused.
    pub fn enter(&self, f: impl FnOnce(&Ctx)) {
        let Some(context) = self.context.borrow().clone() else {
            return;
        };
        self.in_js.set(true);
        context.with(|ctx| {
            f(&ctx);
            self.settle(&ctx);
        });
        self.in_js.set(false);
    }

    /// Frees every handle and the dispatch function; the runtime can be dropped after this.
    pub fn shutdown(&self) {
        for (_, source) in self.timers.borrow_mut().drain() {
            source.remove();
        }
        let handlers: Vec<u32> = self.handlers.borrow().keys().copied().collect();
        handlers.into_iter().for_each(|h| self.disconnect(h));
        let widgets: Vec<u32> = self.widgets.borrow().keys().copied().collect();
        widgets.into_iter().for_each(|w| self.destroy(w));
        self.queued.borrow_mut().clear();
        self.dispatch.borrow_mut().take();
        self.context.borrow_mut().take();
    }

    // GTK can emit synchronously inside a host call, while the runtime is borrowed: queue it, and
    // the host call runs it before returning (see `flush`).
    fn deliver(&self, callback: u32, kind: &'static str, payload: Option<String>) {
        let delivery = Delivery { callback, kind, payload };
        if self.in_js.get() {
            self.queued.borrow_mut().push_back(delivery);
        } else {
            self.enter(|ctx| self.call_dispatch(ctx, delivery));
        }
    }

    fn settle(&self, ctx: &Ctx) {
        loop {
            engine::drain(ctx);
            if !self.flush(ctx) {
                break;
            }
        }
    }

    // Runs deliveries queued during a host call; true if there were any.
    fn flush(&self, ctx: &Ctx) -> bool {
        let mut any = false;
        loop {
            let next = self.queued.borrow_mut().pop_front();
            let Some(delivery) = next else { return any };
            any = true;
            self.call_dispatch(ctx, delivery);
        }
    }

    fn call_dispatch(&self, ctx: &Ctx, d: Delivery) {
        let Some(saved) = self.dispatch.borrow().clone() else {
            return;
        };
        let result = saved
            .restore(ctx)
            .and_then(|f| f.call::<_, ()>((d.callback, d.kind, d.payload)));
        if let Err(e) = result {
            engine::report(ctx, "a callback", e);
        }
    }

    fn add_widget(&self, widget: impl IsA<gtk::Widget>) -> u32 {
        let id = self.take_id();
        self.widgets.borrow_mut().insert(id, widget.upcast());
        id
    }

    fn take_id(&self) -> u32 {
        let id = self.next_id.get();
        self.next_id.set(id + 1);
        id
    }

    fn widget<T: IsA<gtk::Widget>>(&self, id: u32) -> Option<T> {
        self.widgets.borrow().get(&id)?.clone().downcast().ok()
    }

    fn connect_clicked(self: &Rc<Self>, id: u32, callback: u32) -> u32 {
        let Some(button) = self.widget::<gtk::Button>(id) else {
            return 0;
        };
        let weak = Rc::downgrade(self);
        let handler = button.connect_clicked(move |_| {
            if let Some(bridge) = weak.upgrade() {
                bridge.deliver(callback, "event", None);
            }
        });
        let handler_id = self.take_id();
        self.handlers.borrow_mut().insert(handler_id, (id, handler));
        handler_id
    }

    fn disconnect(&self, handler_id: u32) {
        let Some((widget_id, handler)) = self.handlers.borrow_mut().remove(&handler_id) else {
            return;
        };
        if let Some(widget) = self.widget::<gtk::Widget>(widget_id) {
            widget.disconnect(handler);
        }
    }

    fn destroy(&self, id: u32) {
        let owned: Vec<u32> = (self.handlers.borrow().iter())
            .filter(|(_, (w, _))| *w == id)
            .map(|(h, _)| *h)
            .collect();
        owned.into_iter().for_each(|h| self.disconnect(h));
        let Some(widget) = self.widgets.borrow_mut().remove(&id) else {
            return;
        };
        match widget.parent().and_then(|p| p.downcast::<gtk::Box>().ok()) {
            Some(parent) => parent.remove(&widget),
            None => widget.unparent(),
        }
    }

    fn set_text(&self, id: u32, text: &str) {
        if let Some(label) = self.widget::<gtk::Label>(id) {
            label.set_text(text);
        } else if let Some(button) = self.widget::<gtk::Button>(id) {
            button.set_label(text);
        }
    }

    fn text(&self, id: u32) -> String {
        if let Some(label) = self.widget::<gtk::Label>(id) {
            return label.text().into();
        }
        let button = self.widget::<gtk::Button>(id);
        button.and_then(|b| b.label()).map(Into::into).unwrap_or_default()
    }

    fn add_timer(self: &Rc<Self>, ms: u32, callback: u32) -> u32 {
        let weak = Rc::downgrade(self);
        let source = glib::timeout_add_local(Duration::from_millis(ms.into()), move || {
            match weak.upgrade() {
                Some(bridge) => bridge.deliver(callback, "event", None),
                None => return glib::ControlFlow::Break,
            }
            glib::ControlFlow::Continue
        });
        let id = self.take_id();
        self.timers.borrow_mut().insert(id, source);
        id
    }

    fn clear_timer(&self, id: u32) {
        if let Some(source) = self.timers.borrow_mut().remove(&id) {
            source.remove();
        }
    }

    // The blocking part runs on GLib's thread pool; its result comes back on the main loop.
    fn run_blocking(self: &Rc<Self>, kind: String, arg: String, callback: u32) {
        let handle = gio::spawn_blocking(move || work::run(&kind, &arg));
        let weak = Rc::downgrade(self);
        glib::MainContext::default().spawn_local(async move {
            let result = handle.await.unwrap_or_else(|_| Err("the worker panicked".into()));
            let Some(bridge) = weak.upgrade() else { return };
            match result {
                Ok(value) => bridge.deliver(callback, "ok", Some(value)),
                Err(error) => bridge.deliver(callback, "err", Some(error)),
            }
        });
    }

    fn counts<'js>(&self, ctx: &Ctx<'js>) -> rquickjs::Result<Object<'js>> {
        let counts = Object::new(ctx.clone())?;
        counts.set("widgets", self.widgets.borrow().len())?;
        counts.set("handlers", self.handlers.borrow().len())?;
        counts.set("timers", self.timers.borrow().len())?;
        Ok(counts)
    }
}

// One JS function per host call, each holding a Weak<Bridge>.
macro_rules! host {
    ($obj:ident, $ctx:ident, $weak:ident, $name:literal, |$b:ident $(, $arg:ident : $ty:ty)*| $body:expr) => {{
        let weak: Weak<Bridge> = $weak.clone();
        let f = Function::new($ctx.clone(), move |$($arg: $ty),*| {
            let $b = weak.upgrade().expect("the bridge outlives the runtime");
            $body
        })?;
        $obj.set($name, f)?;
    }};
}

fn install<'js>(ctx: &Ctx<'js>, weak: &Weak<Bridge>) -> rquickjs::Result<()> {
    let h = Object::new(ctx.clone())?;
    host!(h, ctx, weak, "set_dispatch", |b, ctx: Ctx<'js>, f: Function<'js>| {
        *b.dispatch.borrow_mut() = Some(Persistent::save(&ctx, f));
    });
    host!(h, ctx, weak, "label", |b| b.add_widget(gtk::Label::new(None)));
    host!(h, ctx, weak, "button", |b, text: String| b.add_widget(gtk::Button::with_label(&text)));
    host!(h, ctx, weak, "set_text", |b, ctx: Ctx<'js>, id: u32, text: String| {
        b.set_text(id, &text);
        b.flush(&ctx);
    });
    host!(h, ctx, weak, "text", |b, id: u32| b.text(id));
    host!(h, ctx, weak, "bar_count", |b| b.bars.len() as u32);
    host!(h, ctx, weak, "add_to_bar", |b, id: u32, bar: u32| {
        let widget = b.widget::<gtk::Widget>(id);
        if let (Some(w), Some(bar)) = (widget, b.bars.get(bar as usize)) {
            bar.append(&w);
        }
    });
    host!(h, ctx, weak, "connect_clicked", |b, id: u32, cb: u32| b.connect_clicked(id, cb));
    host!(h, ctx, weak, "disconnect", |b, handler: u32| b.disconnect(handler));
    host!(h, ctx, weak, "destroy", |b, ctx: Ctx<'js>, id: u32| {
        b.destroy(id);
        b.flush(&ctx);
    });
    host!(h, ctx, weak, "emit_clicked", |b, ctx: Ctx<'js>, id: u32| {
        if let Some(button) = b.widget::<gtk::Button>(id) {
            button.emit_clicked();
        }
        b.flush(&ctx);
    });
    host!(h, ctx, weak, "timeout", |b, ms: u32, cb: u32| b.add_timer(ms, cb));
    host!(h, ctx, weak, "clear_timer", |b, id: u32| b.clear_timer(id));
    host!(h, ctx, weak, "run_blocking", |b, kind: String, arg: String, cb: u32| {
        b.run_blocking(kind, arg, cb);
    });
    host!(h, ctx, weak, "counts", |b, ctx: Ctx<'js>| b.counts(&ctx));
    host!(h, ctx, weak, "exit", |b, code: i32| (b.quit)(code));
    install_stateless(ctx, &h)?;
    ctx.globals().set("__host", h)
}

// Host calls that need no bridge state.
fn install_stateless<'js>(ctx: &Ctx<'js>, h: &Object<'js>) -> rquickjs::Result<()> {
    h.set("now", Function::new(ctx.clone(), |fmt: String| work::now(&fmt))?)?;
    h.set("thread_id", Function::new(ctx.clone(), work::thread_id)?)?;
    h.set("pss_kb", Function::new(ctx.clone(), work::pss_kb)?)?;
    h.set("monotonic_us", Function::new(ctx.clone(), glib::monotonic_time)?)?;
    h.set("noop", Function::new(ctx.clone(), |x: u32| x)?)?;
    h.set("gc", Function::new(ctx.clone(), |ctx: Ctx<'js>| ctx.run_gc())?)?;
    Ok(())
}
