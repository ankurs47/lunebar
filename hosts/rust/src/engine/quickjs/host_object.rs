// `__host`: each host function, `set_dispatch` for the JS layer's one saved function, and `gc` for
// tests.
use std::cell::RefCell;
use std::rc::Rc;

use rquickjs::prelude::Rest;
use rquickjs::{Ctx, Function, Object, Persistent};

use super::convert::{from_js, to_js};
use super::errors::throw;
use super::{JsValue, Saved, run_queued};
use crate::engine::{Host, HostFn};
use crate::value::{Args, HostError};

pub(super) fn install_host<'js>(
    ctx: &Ctx<'js>,
    host: &Rc<Host>,
    dispatch: &Rc<RefCell<Option<Saved>>>,
) -> rquickjs::Result<()> {
    let object = Object::new(ctx.clone())?;
    for (name, f) in host.take_functions() {
        let function = host_function(ctx, name, f, host.clone(), dispatch.clone())?;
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

// The host function `f` as a JS function: plain values in, a plain value or a thrown error out.
fn host_function<'js>(
    ctx: &Ctx<'js>,
    name: &'static str,
    f: Rc<HostFn>,
    host: Rc<Host>,
    dispatch: Rc<RefCell<Option<Saved>>>,
) -> rquickjs::Result<Function<'js>> {
    Function::new(
        ctx.clone(),
        move |ctx: Ctx<'js>, args: Rest<JsValue<'js>>| -> rquickjs::Result<JsValue<'js>> {
            let result = match args.0.iter().map(from_js).collect::<Result<Vec<_>, _>>() {
                Ok(args) => {
                    let result = f(Args(args));
                    // GTK may have emitted signals during the call; they run before it returns.
                    // Not `settle`: promise jobs wait for the entry's end, as in any JS turn.
                    run_queued(&ctx, &host, &dispatch);
                    result
                }
                Err(message) => Err(HostError::invalid(message)),
            };
            match result {
                Ok(value) => to_js(&ctx, &value),
                Err(e) => {
                    let e = e.in_function(name);
                    Err(throw(&ctx, e.name(), &e.message))
                }
            }
        },
    )?
    .with_name(name)
}
