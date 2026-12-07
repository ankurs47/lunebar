// The engine's resolver and loader, from the host's module loader.
use std::rc::Rc;

use rquickjs::loader::{ImportAttributes, Loader, Resolver};
use rquickjs::module::Declared;
use rquickjs::{Ctx, Module};

use super::errors::throw;
use crate::engine::Host;

pub(super) struct Modules(pub(super) Rc<Host>);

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
