// One built-in service of `Services` (architecture.md, "Service base"): made on its first access,
// with the options the config last gave it. A config read before the service exists is kept and
// applied when it's made, so a service nothing reads is never made for its options; one that
// exists takes them at once, the omitted ones back to their defaults.
use std::cell::{OnceCell, RefCell};
use std::rc::Rc;
use std::time::Duration;

use super::feeds::DEFAULT_LINGER;
use super::{Service, linger};
use crate::engine::Value;

pub(super) struct Slot {
    name: &'static str,
    /// The options besides `linger` that `set_option` takes.
    options: &'static [&'static str],
    /// Whether it has feeds, and so `linger`.
    lingers: bool,
    make: Box<dyn Fn() -> Rc<dyn Service>>,
    service: OnceCell<Rc<dyn Service>>,
    /// `services.<name>` as the config last gave it.
    config: RefCell<Vec<(String, Value)>>,
}

impl Slot {
    pub fn new<S: Service>(
        name: &'static str,
        options: &'static [&'static str],
        lingers: bool,
        make: impl Fn() -> Rc<S> + 'static,
    ) -> Self {
        Self {
            name,
            options,
            lingers,
            make: Box::new(move || make()),
            service: OnceCell::new(),
            config: RefCell::default(),
        }
    }

    pub fn name(&self) -> &'static str {
        self.name
    }

    /// The service, if it was made.
    pub fn started(&self) -> Option<&Rc<dyn Service>> {
        self.service.get()
    }

    /// The service, made with the config's options on the first call.
    pub fn service(&self) -> &Rc<dyn Service> {
        self.service.get_or_init(|| self.started_with((self.make)()))
    }

    /// Makes `service` the slot's, if it has none yet; whether it did. Tests fake the backend
    /// with it, so the real one is never started.
    pub fn adopt(&self, service: Rc<dyn Service>) -> bool {
        let adopted = self.service.set(self.started_with(service.clone())).is_ok();
        adopted && self.service.get().is_some_and(|s| Rc::ptr_eq(s, &service))
    }

    /// Takes `options` as `services.<name>`: the keys are checked now, the values when they're
    /// applied, which is now if the service exists.
    pub fn configure(&self, options: &Value) -> Result<(), String> {
        let name = self.name;
        let Value::Object(entries) = options else {
            return Err(format!("services.{name}: an object of options"));
        };
        if let Some((key, _)) = entries.iter().find(|(key, _)| !self.is_option(key)) {
            return Err(format!("services.{name}.{key}: {}", self.unknown_option()));
        }
        self.config.replace(entries.clone());
        match self.service.get() {
            Some(service) => self.apply(service),
            None => Ok(()),
        }
    }

    fn started_with(&self, service: Rc<dyn Service>) -> Rc<dyn Service> {
        if let Err(e) = self.apply(&service) {
            log::warn!(target: self.name, "{e}");
        }
        service
    }

    fn is_option(&self, key: &str) -> bool {
        (self.lingers && key == "linger") || self.options.contains(&key)
    }

    // Defaults first, so an option the config dropped on a reload doesn't stay as it was.
    fn apply(&self, service: &Rc<dyn Service>) -> Result<(), String> {
        service.reset_options();
        if let Some(feeds) = service.feeds() {
            feeds.set_linger(DEFAULT_LINGER);
        }
        for (key, value) in self.config.borrow().iter() {
            let result = match (key.as_str(), service.feeds()) {
                ("linger", Some(feeds)) => linger(value).map(|l: Duration| feeds.set_linger(l)),
                _ => service.set_option(key, value),
            };
            result.map_err(|e| format!("services.{}.{key}: {e}", self.name))?;
        }
        Ok(())
    }

    fn unknown_option(&self) -> String {
        let mut names: Vec<&str> = self.options.to_vec();
        if self.lingers {
            names.insert(0, "linger");
        }
        unknown_option(&names)
    }
}

/// The error for an option no service takes, naming those it takes.
pub(super) fn unknown_option(names: &[&str]) -> String {
    if names.is_empty() {
        "unknown option; it takes none".into()
    } else {
        format!("unknown option; options: {}", names.join(", "))
    }
}
