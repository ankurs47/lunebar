// The app's host functions: what boot.js and `BarProvider` tell it. A runtime being tried on a
// reload (pending) may only report how loading went; it touches the bars once it's accepted.
use std::rc::{Rc, Weak};

use super::windows::Placement;
use super::{App, Role, Runtime};
use crate::bridge::{Bridge, add};
use crate::engine::{Args, Host, HostError, Value};

pub(super) fn register(host: &Host, bridge: &Weak<Bridge>, app: &Weak<App>) {
    on(host, bridge, app, "place_bars", |app, (role, runtime), args| {
        runtime.bars.set(args.u32(0)?);
        if role == Role::Active {
            app.send_outputs();
        }
        Ok(Value::Null)
    });
    on_active(host, bridge, app, "set_bars", |app, _, args| {
        let placements =
            args.list(0)?.iter().map(Placement::from_value).collect::<Result<Vec<_>, _>>()?;
        app.place(&placements);
        Ok(Value::Null)
    });
    on_active(host, bridge, app, "set_content", |app, runtime, args| {
        let widget = runtime.bridge.widget(args.u32(1)?)?;
        app.set_content(&args.string(0)?, &widget);
        Ok(Value::Null)
    });
    on(host, bridge, app, "set_styles", |app, (role, runtime), args| {
        let options = args.get(0);
        let theme = options.get("theme").as_str().unwrap_or("default").to_owned();
        let base = options.get("base_style").as_bool().unwrap_or(true);
        *runtime.styles.borrow_mut() = Some((theme, base));
        if role == Role::Active {
            app.apply_styles(&runtime);
        }
        Ok(Value::Null)
    });
    on(host, bridge, app, "config_loaded", |app, (role, runtime), args| {
        let options = args.get(1);
        let notify_errors = options.get("notify_errors").as_bool().unwrap_or(true);
        match role {
            Role::Pending => app.accept(notify_errors),
            Role::Active => {
                app.watch_config(&runtime);
                app.config_ran(notify_errors, options.get("error").as_str());
                // The bars it placed are up: a `msg reload` that came during startup is done.
                app.reloaded(&Ok(()));
            }
        }
        Ok(Value::Null)
    });
    on(host, bridge, app, "config_failed", |app, (role, runtime), args| {
        match role {
            Role::Pending => app.reject(args.string(0)?),
            // Even the default didn't load: watch init.js, so fixing it brings the bars.
            Role::Active => {
                app.watch_config(&runtime);
                let error = args.string(0)?;
                app.config_failed(&error);
                app.reloaded(&Err(error));
            }
        }
        Ok(Value::Null)
    });
    on(host, bridge, app, "is_reload", |_, (role, _), _| Ok((role == Role::Pending).into()));
}

type Handler = fn(&Rc<App>, (Role, Rc<Runtime>), Args) -> Result<Value, HostError>;
type ActiveHandler = fn(&Rc<App>, Rc<Runtime>, Args) -> Result<Value, HostError>;

// A host function only the active runtime reaches the app through: a pending runtime's (a reload
// being tried) answers null, and it touches the bars only once accepted.
fn on_active(
    host: &Host,
    bridge: &Weak<Bridge>,
    app: &Weak<App>,
    name: &'static str,
    f: ActiveHandler,
) {
    let app = app.clone();
    add(host, bridge, name, move |bridge, args| {
        let Some(app) = app.upgrade() else { return Ok(Value::Null) };
        match app.role_of(bridge) {
            Some((Role::Active, runtime)) => f(&app, runtime, args),
            _ => Ok(Value::Null),
        }
    });
}

// A host function for the runtime calling it, if the app still knows it; shut down ones get null.
fn on(host: &Host, bridge: &Weak<Bridge>, app: &Weak<App>, name: &'static str, f: Handler) {
    let app = app.clone();
    add(host, bridge, name, move |bridge, args| {
        let Some(app) = app.upgrade() else { return Ok(Value::Null) };
        match app.role_of(bridge) {
            Some(found) => f(&app, found, args),
            None => Ok(Value::Null),
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::engine::ModuleLoader;

    const DECLARATION: &str = include_str!("../../js/lunebar/host_functions.d.ts");
    const KINDS: [&str; 4] = ["Functions", "Requests", "Openings", "Subscriptions"];
    /// The engine's own (engine/quickjs/host_object.rs).
    const ENGINE_FUNCTIONS: [&str; 2] = ["set_dispatch", "gc"];

    #[test]
    fn declares_every_host_function() {
        let host = Host::new(ModuleLoader::new(&[]), |_, _| {});
        crate::bridge::register_functions(&host, &Weak::new(), true);
        register(&host, &Weak::new(), &Weak::new());
        let mut registered: Vec<&str> =
            host.take_functions().iter().map(|(name, _)| *name).collect();
        registered.extend(ENGINE_FUNCTIONS);
        registered.sort_unstable();
        let mut declared = declared();
        declared.sort_unstable();
        assert_eq!(registered, declared);
    }

    // The members of host_functions.d.ts's four interfaces.
    fn declared() -> Vec<&'static str> {
        let mut names = Vec::new();
        let mut inside = false;
        for line in DECLARATION.lines() {
            if KINDS.iter().any(|kind| line == format!("export interface {kind} {{")) {
                inside = true;
            } else if line == "}" {
                inside = false;
            } else if let Some(name) = member(line).filter(|_| inside) {
                names.push(name);
            }
        }
        names
    }

    // `name` from a member's first line, `    name(` or `    name: {`.
    fn member(line: &str) -> Option<&str> {
        let rest = line.strip_prefix("    ")?;
        let end = rest.find(|c: char| !(c.is_ascii_lowercase() || c == '_'))?;
        let starts_member = matches!(rest[end..].chars().next(), Some('(' | ':'));
        (end > 0 && starts_member).then(|| &rest[..end])
    }
}
