// The QuickJS runtime: embedded modules, console, error reports and the optional promise hook.
use rquickjs::convert::Coerced;
use rquickjs::loader::{BuiltinLoader, BuiltinResolver};
use rquickjs::prelude::Rest;
use rquickjs::promise::{PromiseHookType, PromiseState};
use rquickjs::{CatchResultExt, Context, Ctx, Function, Module, Object, Runtime, Value};

const MODULES: &[(&str, &str)] = &[
    (
        "alien-signals/index.mjs",
        include_str!("../../../js/lunebar/vendor/alien-signals/index.mjs"),
    ),
    (
        "alien-signals/system.mjs",
        include_str!("../../../js/lunebar/vendor/alien-signals/system.mjs"),
    ),
    ("host.js", include_str!("../js/host.js")),
    ("main.js", include_str!("../js/main.js")),
    ("tests.js", include_str!("../js/tests.js")),
];

pub struct Engine {
    // Dropped before the runtime (field order).
    pub context: Context,
    _runtime: Runtime,
}

impl Engine {
    pub fn new(promise_hook: bool) -> rquickjs::Result<Self> {
        let runtime = Runtime::new()?;
        runtime.set_loader(resolver(), loader());
        runtime.set_host_promise_rejection_tracker(Some(Box::new(report_rejection)));
        if promise_hook {
            runtime.set_promise_hook(Some(Box::new(forward_promise_hook)));
        }
        let context = Context::full(&runtime)?;
        context.with(install_console)?;
        Ok(Self { context, _runtime: runtime })
    }
}

fn resolver() -> BuiltinResolver {
    MODULES
        .iter()
        .fold(BuiltinResolver::default(), |r, (name, _)| r.with_module(*name))
}

fn loader() -> BuiltinLoader {
    MODULES
        .iter()
        .fold(BuiltinLoader::default(), |l, (name, src)| l.with_module(*name, *src))
}

/// Imports `name` and runs the jobs it queued. Waits left pending finish on the main loop.
pub fn import(ctx: &Ctx, name: &str) {
    match Module::import(ctx, name).catch(ctx) {
        Ok(promise) => {
            drain(ctx);
            if promise.state() == PromiseState::Rejected {
                let reason = promise.result::<Value>().and_then(|r| r.ok());
                let reason = reason.map(|r| describe(&r)).unwrap_or_default();
                eprintln!("[js] importing {name} failed: {reason}");
            }
        }
        Err(e) => eprintln!("[js] importing {name} failed: {e}"),
    }
}

/// Runs queued Promise jobs until none are left, reporting (and skipping) jobs that throw.
pub fn drain(ctx: &Ctx) {
    while let Err(err) = ctx.drain_jobs() {
        match err.into_value(ctx) {
            Ok(value) => eprintln!("[js] job threw: {}", describe(&value)),
            Err(e) => eprintln!("[js] job threw: {e}"),
        }
    }
}

pub fn report(ctx: &Ctx, what: &str, err: rquickjs::Error) {
    if let rquickjs::Error::Exception = err {
        eprintln!("[js] {what}: {}", describe(&ctx.catch()));
    } else {
        eprintln!("[js] {what}: {err}");
    }
}

fn describe(value: &Value) -> String {
    if let Some(obj) = value.as_object() {
        let message: String = obj.get("message").unwrap_or_default();
        let stack: String = obj.get("stack").unwrap_or_default();
        if !message.is_empty() {
            return format!("{message}\n{stack}");
        }
    }
    value
        .get::<Coerced<String>>()
        .map(|s| s.0)
        .unwrap_or_else(|_| "<unprintable>".into())
}

fn report_rejection<'js>(_ctx: Ctx<'js>, _promise: Value<'js>, reason: Value<'js>, handled: bool) {
    if !handled {
        eprintln!("[js] unhandled rejection: {}", describe(&reason));
    }
}

// Calls globalThis.__promise_hook(type, promise, parent) when the script defines one.
fn forward_promise_hook<'js>(
    ctx: Ctx<'js>,
    kind: PromiseHookType,
    promise: Value<'js>,
    parent: Value<'js>,
) {
    let Ok(hook) = ctx.globals().get::<_, Function>("__promise_hook") else {
        return;
    };
    let name = match kind {
        PromiseHookType::Init => "init",
        PromiseHookType::Before => "before",
        PromiseHookType::After => "after",
        PromiseHookType::Resolve => "resolve",
    };
    let _ = hook.call::<_, ()>((name, promise, parent));
}

fn install_console(ctx: Ctx) -> rquickjs::Result<()> {
    let console = Object::new(ctx.clone())?;
    for level in ["log", "info", "warn", "error", "debug"] {
        let print = Function::new(ctx.clone(), move |args: Rest<Coerced<String>>| {
            let line: Vec<String> = args.0.into_iter().map(|a| a.0).collect();
            eprintln!("[{level}] {}", line.join(" "));
        })?;
        console.set(level, print)?;
    }
    ctx.globals().set("console", console)
}
