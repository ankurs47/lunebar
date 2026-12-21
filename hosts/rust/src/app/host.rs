// The app's host functions: what boot.js and `BarProvider` tell it. A runtime being tried on a
// reload (pending) may only report how loading went; it touches the bars once it's accepted.
// Argument parsing and active-runtime gating are generated from `contract/host.json`.
use std::rc::{Rc, Weak};

use super::windows::Placement;
use super::{App, Role, Runtime};
use crate::bridge::{Bridge, Events, Handle, Resource};
use crate::engine::Host;
use crate::value::{HostError, Value};

include!(concat!(env!("OUT_DIR"), "/app_host_bindings.rs"));

pub(super) fn register(host: &Host, bridge: &Weak<Bridge>, app: &Weak<App>) {
    bindings::register(host, bridge, app, Rc::new(Handlers));
}

struct Handlers;

struct BarsSubscription {
    runtime: Weak<Runtime>,
    callback: u32,
}

impl Drop for BarsSubscription {
    fn drop(&mut self) {
        if let Some(runtime) = self.runtime.upgrade()
            && runtime.bars.get() == self.callback
        {
            runtime.bars.set(0);
        }
    }
}

impl Resource for BarsSubscription {
    const KIND: &'static str = "subscriptions";
}

impl bindings::Handlers for Handlers {
    fn place_bars(
        &self,
        app: &Rc<App>,
        role: Role,
        runtime: &Rc<Runtime>,
        events: Events,
    ) -> Result<Handle, HostError> {
        let callback = events.callback();
        runtime.bars.set(callback);
        if role == Role::Active {
            app.send_outputs();
        }
        Ok(Handle::new(BarsSubscription { runtime: Rc::downgrade(runtime), callback }))
    }

    fn set_bars(
        &self,
        app: &Rc<App>,
        _: &Rc<Runtime>,
        placements: &[Value],
    ) -> Result<Value, HostError> {
        let placements =
            placements.iter().map(Placement::from_value).collect::<Result<Vec<_>, _>>()?;
        app.place(&placements);
        Ok(Value::Null)
    }

    fn set_content(
        &self,
        app: &Rc<App>,
        runtime: &Rc<Runtime>,
        key: String,
        widget: u32,
    ) -> Result<Value, HostError> {
        let widget = runtime.bridge.widget(widget)?;
        app.set_content(&key, &widget);
        Ok(Value::Null)
    }

    fn set_styles(
        &self,
        app: &Rc<App>,
        role: Role,
        runtime: &Rc<Runtime>,
        options: &Value,
    ) -> Result<Value, HostError> {
        let theme = options.get("theme").as_str().unwrap_or("default").to_owned();
        let base = options.get("base_style").as_bool().unwrap_or(true);
        *runtime.styles.borrow_mut() = Some((theme, base));
        if role == Role::Active {
            app.apply_styles(runtime);
        }
        Ok(Value::Null)
    }

    fn config_loaded(
        &self,
        app: &Rc<App>,
        role: Role,
        runtime: &Rc<Runtime>,
        _name: String,
        options: &Value,
    ) -> Result<Value, HostError> {
        let notify_errors = options.get("notify_errors").as_bool().unwrap_or(true);
        match role {
            Role::Pending => app.accept(notify_errors),
            Role::Active => {
                app.watch_config(runtime);
                app.config_ran(notify_errors, options.get("error").as_str());
                // The bars it placed are up: a `msg reload` that came during startup is done.
                app.reloaded(&Ok(()));
            }
        }
        Ok(Value::Null)
    }

    fn config_failed(
        &self,
        app: &Rc<App>,
        role: Role,
        runtime: &Rc<Runtime>,
        message: String,
    ) -> Result<Value, HostError> {
        match role {
            Role::Pending => app.reject(message),
            // Even the default didn't load: watch init.js, so fixing it brings the bars.
            Role::Active => {
                app.watch_config(runtime);
                app.config_failed(&message);
                app.reloaded(&Err(message));
            }
        }
        Ok(Value::Null)
    }

    fn is_reload(&self, _: &Rc<App>, role: Role, _: &Rc<Runtime>) -> Result<Value, HostError> {
        Ok((role == Role::Pending).into())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::bridge::bindings::{ALL_NAMES, ENGINE_FUNCTIONS};
    use crate::engine::ModuleLoader;

    #[test]
    fn registers_every_schema_host_function() {
        let host = Host::new(ModuleLoader::new(&[]), |_, _| {});
        crate::bridge::register_functions(&host, &Weak::new());
        crate::test_host::register(&host, &Weak::new());
        register(&host, &Weak::new(), &Weak::new());
        let mut registered: Vec<&str> =
            host.take_functions().iter().map(|(name, _)| *name).collect();
        registered.extend(ENGINE_FUNCTIONS);
        registered.sort_unstable();
        let mut expected = ALL_NAMES.to_vec();
        expected.sort_unstable();
        assert_eq!(registered, expected);
    }
}
