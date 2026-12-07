// QuickJS-ng through rquickjs: the only module that knows the engine (architecture.md, "The JS
// engine"). Host functions are installed as `__host.<name>`; the JS layer saves one `dispatch`
// function, the only engine value Rust keeps.
use std::cell::{Cell, RefCell};
use std::rc::Rc;
use std::time::Instant;

use rquickjs::convert::Coerced;
use rquickjs::loader::{ImportAttributes, Loader, Resolver};
use rquickjs::module::Declared;
use rquickjs::prelude::Rest;
use rquickjs::promise::PromiseState;
use rquickjs::{
    CatchResultExt, CaughtError, Context, Ctx, Function, Module, Object, Persistent, Runtime,
};

use super::{Delivery, ENTRY_LIMIT, Host, JsEngine, JsError, MemoryUsage, Uncaught, Value};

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
        self.host.set_running(true);
        self.deadline.set(Some(Instant::now() + ENTRY_LIMIT));
        let result = self.context.with(|ctx| {
            let result = f(&ctx);
            loop {
                drain_jobs(&ctx, &self.host);
                if !run_queued(&ctx, &self.host, &self.dispatch) {
                    break;
                }
            }
            result
        });
        self.deadline.set(None);
        self.host.set_running(false);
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

fn engine_error(e: rquickjs::Error) -> JsError {
    JsError::plain(format!("the JS engine: {e}"))
}

fn interrupt_after(deadline: Rc<Cell<Option<Instant>>>) -> Box<dyn FnMut() -> bool> {
    Box::new(move || deadline.get().is_some_and(|d| Instant::now() > d))
}

fn track_rejections(unhandled: Unhandled) -> rquickjs::runtime::RejectionTracker {
    Box::new(move |ctx, promise, reason, handled| {
        let mut list = unhandled.borrow_mut();
        if handled {
            list.retain(|(p, _)| p.clone().restore(&ctx).is_ok_and(|p| p != promise));
        } else {
            list.push((Persistent::save(&ctx, promise), error_of(&reason)));
        }
    })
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

fn install_host<'js>(
    ctx: &Ctx<'js>,
    host: &Rc<Host>,
    dispatch: &Rc<RefCell<Option<Saved>>>,
) -> rquickjs::Result<()> {
    let object = Object::new(ctx.clone())?;
    for (name, f) in host.functions() {
        let (host, dispatch) = (host.clone(), dispatch.clone());
        let function = Function::new(
            ctx.clone(),
            move |ctx: Ctx<'js>, args: Rest<JsValue<'js>>| -> rquickjs::Result<JsValue<'js>> {
                let args = args.0.iter().map(from_js).collect::<Result<Vec<_>, _>>();
                let args = args
                    .map_err(|message| throw(&ctx, "TypeError", &format!("{name}: {message}")))?;
                let result = f(super::Args(args));
                // GTK may have emitted signals during the call; they run before it returns.
                run_queued(&ctx, &host, &dispatch);
                match result {
                    Ok(value) => to_js(&ctx, &value),
                    Err(e) => Err(throw(&ctx, e.name(), &e.message)),
                }
            },
        )?
        .with_name(name)?;
        object.set(name, function)?;
    }
    let saved = dispatch.clone();
    let set_dispatch = Function::new(ctx.clone(), move |ctx: Ctx<'js>, f: Function<'js>| {
        *saved.borrow_mut() = Some(Persistent::save(&ctx, f));
    })?;
    object.set("set_dispatch", set_dispatch)?;
    // For tests that check freeing with a WeakRef.
    object.set("gc", Function::new(ctx.clone(), |ctx: Ctx<'js>| ctx.run_gc())?)?;
    ctx.globals().set("__host", object)
}

fn throw(ctx: &Ctx, name: &str, message: &str) -> rquickjs::Error {
    let make = || -> rquickjs::Result<JsValue> {
        let error = rquickjs::Exception::from_message(ctx.clone(), message)?;
        error.set("name", name)?;
        Ok(error.into_value())
    };
    match make() {
        Ok(error) => ctx.throw(error),
        Err(e) => e,
    }
}

fn caught(e: CaughtError) -> JsError {
    match e {
        CaughtError::Exception(ex) => error_of(&ex.into_value()),
        CaughtError::Value(v) => error_of(&v),
        CaughtError::Error(e) => JsError::plain(e.to_string()),
    }
}

// A thrown value as a JsError: an Error's name, message and stack, anything else as text.
fn error_of(value: &JsValue) -> JsError {
    let Some(object) = value.as_object().filter(|_| !value.is_function()) else {
        let text = value.get::<Coerced<String>>().map(|s| s.0).unwrap_or_default();
        return JsError {
            name: "Error".into(),
            message: format!("threw {text}"),
            ..JsError::default()
        };
    };
    let text =
        |key: &str| object.get::<_, Option<Coerced<String>>>(key).ok().flatten().map(|s| s.0);
    let stack = text("stack").unwrap_or_default();
    let (file, line) = match (text("fileName"), text("lineNumber").and_then(|l| l.parse().ok())) {
        (Some(file), Some(line)) => (Some(file), line),
        _ => top_frame(&stack).map_or((None, 0), |(f, l)| (Some(f), l)),
    };
    JsError {
        name: text("name").unwrap_or_else(|| "Error".into()),
        message: text("message").unwrap_or_default(),
        stack,
        file,
        line,
    }
}

/// The file and line of a QuickJS stack's first frame: `    at f (file:12:3)` or `    at file:12:3`.
pub fn top_frame(stack: &str) -> Option<(String, u32)> {
    stack.lines().find_map(|frame| {
        let at = frame.trim().strip_prefix("at ")?;
        let place = at.rsplit_once(" (").map_or(at, |(_, p)| p.trim_end_matches(')'));
        let (rest, _column) = place.rsplit_once(':')?;
        let (file, line) = rest.rsplit_once(':')?;
        Some((file.to_owned(), line.parse().ok()?))
    })
}

// Plain values nest this deep at most; a deeper (or cyclic) one is an error, not a stack overflow.
const MAX_DEPTH: usize = 64;

fn from_js(value: &JsValue) -> Result<Value, String> {
    from_js_at(value, 0)
}

fn from_js_at(value: &JsValue, depth: usize) -> Result<Value, String> {
    if depth > MAX_DEPTH {
        return Err(format!("a value nested more than {MAX_DEPTH} deep (or a cycle)"));
    }
    if value.is_null() || value.is_undefined() {
        return Ok(Value::Null);
    }
    if let Some(b) = value.as_bool() {
        return Ok(Value::Bool(b));
    }
    if let Some(i) = value.as_int() {
        return Ok(Value::Int(i.into()));
    }
    if let Some(f) = value.as_float() {
        return Ok(Value::Float(f));
    }
    if let Some(s) = value.as_string() {
        return s.to_string().map(Value::String).map_err(|e| e.to_string());
    }
    if let Some(array) = value.as_array() {
        return array
            .iter::<JsValue>()
            .map(|v| from_js_at(&v.map_err(|e| e.to_string())?, depth + 1))
            .collect::<Result<_, _>>()
            .map(Value::Array);
    }
    if value.is_function() {
        return Err("a function can't cross to the host; pass a callback id".into());
    }
    let Some(object) = value.as_object() else {
        return Err(format!("can't pass a {}", value.type_name()));
    };
    let fields = object.props::<String, JsValue>().map(|entry| {
        let (key, v) = entry.map_err(|e| e.to_string())?;
        Ok((key, from_js_at(&v, depth + 1)?))
    });
    fields.collect::<Result<_, String>>().map(Value::Object)
}

fn to_js<'js>(ctx: &Ctx<'js>, value: &Value) -> rquickjs::Result<JsValue<'js>> {
    Ok(match value {
        Value::Null => JsValue::new_null(ctx.clone()),
        Value::Bool(b) => JsValue::new_bool(ctx.clone(), *b),
        Value::Int(i) => match i32::try_from(*i) {
            Ok(small) => JsValue::new_int(ctx.clone(), small),
            Err(_) => JsValue::new_float(ctx.clone(), *i as f64),
        },
        Value::Float(f) => JsValue::new_float(ctx.clone(), *f),
        Value::String(s) => rquickjs::String::from_str(ctx.clone(), s)?.into_value(),
        Value::Array(items) => {
            let array = rquickjs::Array::new(ctx.clone())?;
            for (i, item) in items.iter().enumerate() {
                array.set(i, to_js(ctx, item)?)?;
            }
            array.into_value()
        }
        Value::Object(fields) => {
            let object = Object::new(ctx.clone())?;
            for (key, v) in fields {
                object.set(key.as_str(), to_js(ctx, v)?)?;
            }
            object.into_value()
        }
    })
}

// The engine's resolver and loader, from the host's module loader.
struct Modules(Rc<Host>);

impl Resolver for Modules {
    fn resolve<'js>(
        &mut self,
        ctx: &Ctx<'js>,
        base: &str,
        name: &str,
        _: Option<ImportAttributes<'js>>,
    ) -> rquickjs::Result<String> {
        self.0.modules.resolve(base, name).map_err(|message| throw(ctx, "Error", &message))
    }
}

impl Loader for Modules {
    fn load<'js>(
        &mut self,
        ctx: &Ctx<'js>,
        name: &str,
        _: Option<ImportAttributes<'js>>,
    ) -> rquickjs::Result<Module<'js, Declared>> {
        let source = self.0.modules.load(name).map_err(|message| throw(ctx, "Error", &message))?;
        Module::declare(ctx.clone(), name, source)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn frames_with_and_without_a_function_name() {
        let stack = "    at load (/home/u/init.js:12:5)\n    at <anonymous> (lunebar:/lunebar/boot.js:3:1)\n";
        assert_eq!(top_frame(stack), Some(("/home/u/init.js".into(), 12)));
        assert_eq!(top_frame("    at /home/u/a.js:7:1\n"), Some(("/home/u/a.js".into(), 7)));
        assert_eq!(top_frame(""), None);
    }
}
