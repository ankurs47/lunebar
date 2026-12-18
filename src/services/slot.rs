// One built-in service of `Services` (architecture.md, "Service base"): made on its first access,
// with the options the config last gave it. The options are checked when the config is read, with
// no service; they're applied when the service is made, so one nothing reads is never made for its
// options, and at once to one that exists, where those the config omits go back to their defaults.
use std::cell::{OnceCell, RefCell};
use std::rc::Rc;

use super::feeds::DEFAULT_LINGER;
use super::{Service, linger};
use crate::engine::Value;

/// Checks the value of a service's option, `Err` saying what it should be.
pub(super) type Check = fn(&str, &Value) -> Result<(), String>;

pub(super) struct Slot {
    name: &'static str,
    /// The options besides `linger` that `check` and `set_option` take.
    options: &'static [&'static str],
    check: Check,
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
        check: Check,
        lingers: bool,
        make: impl Fn() -> Rc<S> + 'static,
    ) -> Self {
        Self {
            name,
            options,
            check,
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
        self.service.get_or_init(|| self.fresh((self.make)()))
    }

    /// Makes `service` the slot's, if it has none yet; whether it did. Tests fake the backend
    /// with it, so the real one is never started.
    pub fn adopt(&self, service: Rc<dyn Service>) -> bool {
        if self.service.get().is_some() {
            return false;
        }
        self.service.set(self.fresh(service)).is_ok()
    }

    /// Checks `options` as `services.<name>`, keys and values, changing nothing.
    pub fn check(&self, options: &Value) -> Result<Vec<(String, Value)>, String> {
        let name = self.name;
        let Value::Object(entries) = options else {
            return Err(format!("services.{name}: an object of options"));
        };
        for (key, value) in entries {
            let checked = match key.as_str() {
                "linger" if self.lingers => linger(value).map(drop),
                key if self.options.contains(&key) => (self.check)(key, value),
                _ => Err(self.unknown_option()),
            };
            checked.map_err(|e| format!("services.{name}.{key}: {e}"))?;
        }
        Ok(entries.clone())
    }

    /// Takes the checked `entries` as the config, and applies them to the service if it's made.
    pub fn configure(&self, entries: Vec<(String, Value)>) {
        self.config.replace(entries);
        if let Some(service) = self.service.get() {
            self.apply(service, false);
        }
    }

    // A service just made is at its defaults already: only the config's options are set.
    fn fresh(&self, service: Rc<dyn Service>) -> Rc<dyn Service> {
        self.apply(&service, true);
        service
    }

    fn apply(&self, service: &Rc<dyn Service>, fresh: bool) {
        let config = self.config.borrow();
        let given = |key: &str| config.iter().find(|(k, _)| k == key).map(|(_, v)| v);
        for &key in self.options {
            match given(key) {
                Some(value) => {
                    if let Err(e) = service.set_option(key, value) {
                        log::warn!(target: self.name, "services.{}.{key}: {e}", self.name);
                    }
                }
                None if !fresh => service.reset_option(key),
                None => {}
            }
        }
        let Some(feeds) = service.feeds() else { return };
        match given("linger").map(linger) {
            Some(Ok(linger)) => feeds.set_linger(linger),
            _ if !fresh => feeds.set_linger(DEFAULT_LINGER),
            _ => {}
        }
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
