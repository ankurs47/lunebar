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
    on(host, bridge, app, "set_bars", |app, (role, _), args| {
        let Value::Array(items) = args.get(0) else {
            return Err(HostError::invalid("set_bars: a list of placements"));
        };
        let placements = items.iter().map(Placement::from_value).collect::<Result<Vec<_>, _>>()?;
        if role == Role::Active {
            app.place(&placements);
        }
        Ok(Value::Null)
    });
    on(host, bridge, app, "set_content", |app, (role, runtime), args| {
        let widget = runtime.bridge.widget(args.u32(1)?)?;
        if role == Role::Active {
            app.set_content(&args.string(0)?, &widget);
        }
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
    on(host, bridge, app, "config_loaded", |app, (role, runtime), _| {
        match role {
            Role::Pending => app.accept(),
            Role::Active => app.watch_config(&runtime),
        }
        Ok(Value::Null)
    });
    on(host, bridge, app, "config_failed", |app, (role, runtime), _| {
        match role {
            Role::Pending => app.reject(),
            // Even the default didn't load: watch init.js, so fixing it brings the bars.
            Role::Active => app.watch_config(&runtime),
        }
        Ok(Value::Null)
    });
    on(host, bridge, app, "caps", |app, _, _| Ok(app.caps().to_value()));
    on(host, bridge, app, "is_reload", |_, (role, _), _| Ok((role == Role::Pending).into()));
}

type Handler = fn(&Rc<App>, (Role, Rc<Runtime>), Args) -> Result<Value, HostError>;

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
