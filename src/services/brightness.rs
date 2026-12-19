// `svc.brightness` (services.md): backlights and DDC/CI monitors in one `levels` feed, `level` as
// a shortcut for the first display (the backlight, else the first monitor), and a `live` hold for
// fast DDC/CI reads while a slider shows. Writes coalesce per display and never go below `min`.
use std::cell::Cell;
use std::rc::{Rc, Weak};

use super::Service;
use super::backed::Backed;
use super::feeds::Feeds;
use super::published::Published;
use super::setter::{Sent, Setter, nothing_sent, sent_when_done};
use super::table::{Field, ItemField, Kind, Table};
use crate::brightness::{Backend, Display, Follow, Snapshot};
use crate::engine::{HostError, Value};

static TABLE: Table = Table {
    name: "brightness",
    fields: &[
        Field::new("available", Kind::Value).feed("levels"),
        Field::new("level", Kind::Value).feed("levels").writable(),
        Field::new("displays", Kind::List).feed("levels"),
    ],
    item_writes: &[ItemField { list: "displays", name: "level" }],
    holds: &["live"],
    ..Table::NONE
};

const DEFAULT_MIN: u32 = 1;

pub struct BrightnessService {
    backed: Rc<Backed<dyn Backend>>,
    setter: Rc<Setter<String>>,
    min: Cell<u32>,
    ddc: Cell<bool>,
}

impl BrightnessService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        Rc::new_cyclic(|weak: &Weak<Self>| Self {
            backed: Backed::new(&TABLE, backend, follow_of, values),
            setter: Setter::new("brightness", sender(weak.clone())),
            min: Cell::new(DEFAULT_MIN),
            ddc: Cell::new(true),
        })
    }

    /// Swaps the backend: tests fake the displays with it.
    pub fn use_backend(&self, backend: Rc<dyn Backend>) {
        backend.use_ddc(self.ddc.get());
        self.backed.use_backend(backend);
    }

    fn use_ddc(&self, on: bool) {
        self.ddc.set(on);
        self.backed.backend().use_ddc(on);
    }

    // The display a write goes to: the item's, or the first for `level`.
    fn target(&self, list: Option<&str>, id: &Value) -> Option<Display> {
        let displays = self.backed.backend().snapshot().displays;
        match list {
            None => displays.into_iter().next(),
            Some(_) => displays.into_iter().find(|d| Some(d.id.as_str()) == id.as_str()),
        }
    }
}

impl Service for BrightnessService {
    fn published(&self) -> &Rc<Published> {
        self.backed.published()
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(self.backed.feeds())
    }

    fn write(
        &self,
        list: Option<&str>,
        id: &Value,
        field: &str,
        value: &Value,
    ) -> Result<(), HostError> {
        if field != "level" || list.is_some_and(|l| l != "displays") {
            return Err(HostError::invalid(format!("brightness: {field} isn't writable")));
        }
        let Some(level) = value.as_f64().filter(|v| v.is_finite()) else {
            return Err(HostError::invalid("brightness: level: a number from 0 to 100"));
        };
        let level = level.round().clamp(f64::from(self.min.get()), 100.0) as u32;
        self.backed.feeds().touch("levels");
        let Some(display) = self.target(list, id) else {
            log::warn!(target: "brightness", "no display {id:?} to set");
            return Ok(());
        };
        let current = display.level.map_or(Value::Null, Value::from);
        self.setter.write(display.id, level.into(), &current);
        Ok(())
    }

    fn reset_option(&self, name: &str) {
        match name {
            "ddc" if !self.ddc.get() => self.use_ddc(true),
            "ddc" => {}
            _ => self.min.set(DEFAULT_MIN),
        }
    }

    fn set_option(&self, name: &str, value: &Value) -> Result<(), String> {
        match setting(name, value)? {
            Setting::Ddc(on) => self.use_ddc(on),
            Setting::Min(min) => self.min.set(min),
        }
        Ok(())
    }
}

enum Setting {
    Ddc(bool),
    Min(u32),
}

/// Checks `services.brightness.<name>` without a service.
pub(super) fn check_option(name: &str, value: &Value) -> Result<(), String> {
    setting(name, value).map(drop)
}

fn setting(name: &str, value: &Value) -> Result<Setting, String> {
    match name {
        "ddc" => value.as_bool().map(Setting::Ddc).ok_or_else(|| "true or false".into()),
        "min" => {
            let min = value.as_f64().filter(|m| (0.0..=100.0).contains(m));
            min.map(|m| Setting::Min(m.round() as u32))
                .ok_or_else(|| "a level from 0 to 100".into())
        }
        _ => Err("not an option".into()),
    }
}

fn follow_of(feeds: &Feeds) -> Follow {
    let live = feeds.running("live");
    Follow { levels: live || feeds.running("levels"), live }
}

// The setter's sender: each coalesced write asks the current backend for the level.
fn sender(weak: Weak<BrightnessService>) -> impl Fn(&String, &Value) -> Sent {
    move |id, value| {
        let Some(service) = weak.upgrade() else { return nothing_sent() };
        let level = value.as_i64().unwrap_or(0).clamp(0, 100) as u32;
        sent_when_done(|done| service.backed.backend().set_level(id, level, done))
    }
}

// The fields' values in the table's order.
fn values(s: &Snapshot) -> Vec<Value> {
    let level = s.displays.first().and_then(|d| d.level);
    vec![
        (!s.displays.is_empty()).into(),
        level.map_or(Value::Null, Value::from),
        Value::Array(s.displays.iter().map(display).collect()),
    ]
}

fn display(d: &Display) -> Value {
    Value::object([
        ("id", d.id.as_str().into()),
        ("name", d.name.as_str().into()),
        ("kind", d.kind.name().into()),
        ("level", d.level.map_or(Value::Null, Value::from)),
        ("output", d.output.as_deref().into()),
    ])
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::brightness::Kind as DisplayKind;
    use crate::brightness::fake::Fake;
    use crate::testing::on_main_context;
    use crate::testing::typedefs::assert_typedefs_match;

    fn shown(id: &str, kind: DisplayKind, level: u32) -> Display {
        Display { id: id.into(), name: id.into(), kind, level: Some(level), output: None }
    }

    fn faked() -> (Rc<BrightnessService>, Rc<Fake>) {
        let fake = Rc::new(Fake::default());
        let service = BrightnessService::new(fake.clone());
        service.backed.feeds().set_linger(std::time::Duration::ZERO);
        fake.set(Snapshot {
            displays: vec![
                shown("backlight:intel", DisplayKind::Backlight, 40),
                shown("ddc:6", DisplayKind::Ddc, 70),
            ],
        });
        (service, fake)
    }

    #[test]
    fn the_first_display_is_the_level_and_all_are_listed() {
        let (service, _) = faked();
        let values = service.backed.published().values();
        assert_eq!(*values.get("available"), Value::from(true));
        assert_eq!(*values.get("level"), Value::from(40u32));
        let Value::Array(displays) = values.get("displays") else { panic!("a list") };
        assert_eq!(*displays[1].get("kind"), Value::from("ddc"));
        assert_eq!(*displays[1].get("output"), Value::Null);
    }

    #[test]
    fn a_live_hold_follows_the_levels_fast() {
        let (service, fake) = faked();
        assert_eq!(fake.following(), Follow::default());
        let levels = service.backed.feeds().acquire("levels");
        assert_eq!(fake.following(), Follow { levels: true, live: false });
        let live = service.backed.feeds().acquire("live");
        assert_eq!(fake.following(), Follow { levels: true, live: true });
        drop(levels);
        assert_eq!(fake.following(), Follow { levels: true, live: true }, "live alone follows");
        drop(live);
        assert_eq!(fake.following(), Follow::default());
    }

    #[test]
    fn writes_go_to_their_display_and_never_below_min() {
        on_main_context(|| {
            let (service, fake) = faked();
            let ddc = Value::from("ddc:6");
            service.write(None, &Value::Null, "level", &55.4.into()).expect("a write");
            crate::testing::turn();
            service.write(Some("displays"), &ddc, "level", &0i64.into()).expect("a write");
            crate::testing::turn();
            service.set_option("min", &10i64.into()).expect("a min");
            service.write(None, &Value::Null, "level", &(-5i64).into()).expect("a write");
            let sent = fake.take_requests();
            let sent: Vec<(&str, u32)> = sent.iter().map(|(id, l)| (id.as_str(), *l)).collect();
            assert_eq!(sent, [("backlight:intel", 55), ("ddc:6", 1), ("backlight:intel", 10)]);
            assert!(service.write(None, &Value::Null, "level", &"x".into()).is_err());
            assert!(service.write(None, &Value::Null, "available", &1i64.into()).is_err());
        });
    }

    #[test]
    fn a_write_equal_to_the_level_sends_nothing() {
        on_main_context(|| {
            let (service, fake) = faked();
            service.write(None, &Value::Null, "level", &40i64.into()).expect("a write");
            assert!(fake.take_requests().is_empty());
        });
    }

    #[test]
    fn options_are_checked_and_ddc_reaches_the_backend() {
        let (service, fake) = faked();
        assert!(service.set_option("ddc", &1i64.into()).is_err());
        assert!(service.set_option("min", &101i64.into()).is_err());
        assert!(service.set_option("nope", &1i64.into()).is_err(), "unknown options are refused");
        service.set_option("ddc", &false.into()).expect("ddc");
        assert_eq!(fake.take_requests(), [("ddc".to_owned(), 0)]);
        let swapped = Rc::new(Fake::default());
        service.use_backend(swapped.clone());
        assert_eq!(swapped.take_requests(), [("ddc".to_owned(), 0)], "a new backend is told");
    }

    #[test]
    fn an_omitted_option_goes_back_to_its_default() {
        let (service, fake) = faked();
        service.set_option("ddc", &false.into()).expect("ddc");
        service.set_option("min", &20i64.into()).expect("min");
        fake.take_requests();
        service.reset_option("min");
        assert!(fake.take_requests().is_empty(), "min is the service's own");
        service.reset_option("ddc");
        assert_eq!(fake.take_requests(), [("ddc".to_owned(), 1)]);
        assert!(check_option("ddc", &"yes".into()).is_err());
        assert!(check_option("min", &50i64.into()).is_ok());
    }

    #[test]
    fn the_svc_js_typedefs_name_what_it_publishes() {
        let (service, _) = faked();
        assert_typedefs_match(service.backed.published());
    }
}
