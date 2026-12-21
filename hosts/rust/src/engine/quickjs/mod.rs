// QuickJS-ng through rquickjs: the only module that knows the engine (architecture.md, "The JS
// engine"). Host functions are installed as `__host.<name>` (host_object.rs); the JS layer saves
// one `dispatch` function, the only engine value Rust keeps. Values cross as plain `Value`s
// (convert.rs) and thrown values as `JsError`s (errors.rs).
mod convert;
mod errors;
mod host_object;
mod modules;

use std::cell::{Cell, RefCell};
use std::rc::Rc;
use std::time::Instant;

use rquickjs::promise::PromiseState;
use rquickjs::{CatchResultExt, Context, Ctx, Function, Module, Persistent, Runtime};

use super::{Delivery, ENTRY_LIMIT, Host, JsEngine, JsError, MemoryUsage, Uncaught};
use convert::to_js;
use errors::{caught, engine_error, error_of};
use host_object::install_host;
use modules::Modules;

type JsValue<'js> = rquickjs::Value<'js>;

// How deep JS may recurse: QuickJS's 1 MB default overflows on a chain of 1000 derives
// (tools/bench/signals.js). JS runs on the main thread, whose stack is 8 MB.
const MAX_STACK: usize = 4 * 1024 * 1024;
type Saved = Persistent<Function<'static>>;
// Promises rejected with no handler yet; reported after the entry's jobs if none is attached.
type Unhandled = Rc<RefCell<Vec<(Persistent<JsValue<'static>>, JsError)>>>;

pub struct QuickJs {
    host: Rc<Host>,
    dispatch: Rc<RefCell<Option<Saved>>>,
    unhandled: Unhandled,
    deadline: Rc<Cell<Option<Instant>>>,
    // Dropped after the persistent values above are released (see Drop), and before the runtime.
    context: Context,
    #[allow(dead_code)]
    runtime: Runtime,
}

impl JsEngine for QuickJs {
    fn new(host: Rc<Host>) -> Result<Self, JsError> {
        let runtime = Runtime::new().map_err(engine_error)?;
        let deadline = Rc::new(Cell::new(None));
        let unhandled = Unhandled::default();
        runtime.set_loader(Modules(host.clone()), Modules(host.clone()));
        runtime.set_interrupt_handler(Some(interrupt_after(deadline.clone())));
        runtime.set_max_stack_size(MAX_STACK);
        runtime.set_host_promise_rejection_tracker(Some(track_rejections(unhandled.clone())));
        let context = Context::full(&runtime).map_err(engine_error)?;
        let dispatch = Rc::new(RefCell::new(None));
        context.with(|ctx| install_host(&ctx, &host, &dispatch)).map_err(engine_error)?;
        Ok(Self { host, dispatch, unhandled, deadline, context, runtime })
    }

    fn import(&self, specifier: &str) -> Result<(), JsError> {
        self.enter(|ctx| {
            let promise = Module::import(ctx, specifier).catch(ctx).map_err(caught)?;
            drain_jobs(ctx, &self.host);
            if promise.state() != PromiseState::Rejected {
                return Ok(());
            }
            // Returned as the error, so not reported again as an unhandled rejection.
            let rejected = promise.clone().into_value();
            self.unhandled
                .borrow_mut()
                .retain(|(p, _)| p.clone().restore(ctx).is_ok_and(|p| p != rejected));
            match promise.result::<JsValue>().map(|r| r.catch(ctx)) {
                Some(Err(e)) => Err(caught(e)),
                _ => Err(JsError::plain("the module failed")),
            }
        })
    }

    fn dispatch(&self, delivery: Delivery) {
        self.enter(|ctx| call_dispatch(ctx, &self.host, &self.dispatch, delivery));
    }

    fn memory(&self) -> MemoryUsage {
        let m = self.runtime.memory_usage();
        MemoryUsage {
            bytes: m.memory_used_size,
            objects: m.obj_count,
            strings: m.str_count,
            functions: m.js_func_count,
            shapes: m.shape_count,
            atoms: m.atom_count,
        }
    }

    fn shutdown(&self) {
        self.dispatch.borrow_mut().take();
        self.unhandled.borrow_mut().clear();
        self.host.clear_queue();
    }
}

impl QuickJs {
    // One entry into JS: `f`, then jobs and queued deliveries until both are empty, then the
    // rejections still unhandled. Nested entries can't happen: deliveries during JS are queued.
    fn enter<R>(&self, f: impl FnOnce(&Ctx) -> R) -> R {
        let result = {
            let _entered = EnterGuard::new(&self.host, &self.deadline);
            self.context.with(|ctx| {
                let result = f(&ctx);
                settle(&ctx, &self.host, &self.dispatch);
                result
            })
        };
        self.report_unhandled();
        result
    }

    fn report_unhandled(&self) {
        let rejected = std::mem::take(&mut *self.unhandled.borrow_mut());
        for (_, error) in rejected {
            self.host.report(Uncaught::Rejection, error);
        }
    }
}

impl Drop for QuickJs {
    fn drop(&mut self) {
        self.shutdown();
    }
}

fn interrupt_after(deadline: Rc<Cell<Option<Instant>>>) -> Box<dyn FnMut() -> bool> {
    Box::new(move || deadline.get().is_some_and(|d| Instant::now() > d))
}

fn track_rejections(unhandled: Unhandled) -> rquickjs::runtime::RejectionTracker {
    Box::new(move |ctx, promise, reason, handled| {
        // Computed before the borrow: reading the reason runs JS, which may reject another promise.
        let error = (!handled).then(|| error_of(&reason));
        let mut list = unhandled.borrow_mut();
        match error {
            Some(error) => list.push((Persistent::save(&ctx, promise), error)),
            None => list.retain(|(p, _)| p.clone().restore(&ctx).is_ok_and(|p| p != promise)),
        }
    })
}

// Marks the host as running JS and starts the entry's clock; undone when dropped, so a panic out of
// a host function leaves neither set (the next entry would queue its deliveries forever).
struct EnterGuard<'a> {
    host: &'a Host,
    deadline: &'a Cell<Option<Instant>>,
}

impl<'a> EnterGuard<'a> {
    fn new(host: &'a Host, deadline: &'a Cell<Option<Instant>>) -> Self {
        host.set_running(true);
        deadline.set(Some(Instant::now() + ENTRY_LIMIT));
        Self { host, deadline }
    }
}

impl Drop for EnterGuard<'_> {
    fn drop(&mut self) {
        self.deadline.set(None);
        self.host.set_running(false);
    }
}

// Runs promise jobs and queued deliveries until both are empty.
fn settle(ctx: &Ctx, host: &Host, dispatch: &RefCell<Option<Saved>>) {
    loop {
        drain_jobs(ctx, host);
        if !run_queued(ctx, host, dispatch) {
            break;
        }
    }
}

fn drain_jobs(ctx: &Ctx, host: &Host) {
    while let Err(e) = ctx.drain_jobs() {
        let error =
            e.into_value(ctx).map_or_else(|e| JsError::plain(e.to_string()), |v| error_of(&v));
        host.report(Uncaught::Job, error);
    }
}

// Runs the deliveries queued while JS ran; whether there were any.
fn run_queued(ctx: &Ctx, host: &Host, dispatch: &RefCell<Option<Saved>>) -> bool {
    let mut any = false;
    while let Some(delivery) = host.next_queued() {
        any = true;
        call_dispatch(ctx, host, dispatch, delivery);
    }
    any
}

fn call_dispatch(ctx: &Ctx, host: &Host, dispatch: &RefCell<Option<Saved>>, d: Delivery) {
    let Some(saved) = dispatch.borrow().clone() else { return };
    let result = saved.restore(ctx).and_then(|f| {
        let payload = to_js(ctx, &d.payload)?;
        f.call::<_, ()>((d.callback, d.kind, payload))
    });
    if let Err(e) = result.catch(ctx) {
        host.report(Uncaught::Callback, caught(e));
    }
}
