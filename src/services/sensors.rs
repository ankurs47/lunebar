// `svc.sensors` (services.md): every hwmon reading as a live item, and the CPU's temperature, picked
// by `services.sensors.temperature` or from the known CPU drivers. No readings is `available: false`.
use std::cell::{Cell, RefCell};
use std::rc::Rc;
use std::time::Duration;

use super::Service;
use super::backed::Backed;
use super::feeds::Feeds;
use super::published::Published;
use super::table::{Field, Kind, Table};
use crate::engine::Value;
use crate::sensors::{Backend, DEFAULT_INTERVAL, Kind as ReadingKind, Reading, Snapshot};

static TABLE: Table = Table {
    name: "sensors",
    fields: &[
        Field::new("available", Kind::Value).feed("sensors"),
        Field::new("readings", Kind::List).feed("sensors"),
        Field::new("cpu", Kind::Item("readings")).feed("sensors"),
        Field::new("temperature", Kind::Value).feed("sensors"),
    ],
    ..Table::NONE
};

/// The CPU's temperature by driver, best first: AMD's control temperature, the out-of-tree
/// zenpower's die, Intel's package, then ARM's SoC and the firmware's zone (any of their inputs).
const CPU_SENSORS: [(&str, Option<&str>); 5] = [
    ("k10temp", Some("Tctl")),
    ("zenpower", Some("Tdie")),
    ("coretemp", Some("Package id 0")),
    ("cpu_thermal", None),
    ("acpitz", None),
];

/// `services.sensors.temperature`: a chip's name and an input's label.
type Choice = Rc<RefCell<Option<(String, String)>>>;

pub struct SensorsService {
    backed: Rc<Backed<dyn Backend>>,
    choice: Choice,
    interval: Cell<Option<Duration>>,
}

impl SensorsService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        let choice = Choice::default();
        let chosen = choice.clone();
        let values = move |s: &Snapshot| values(s, chosen.borrow().as_ref());
        let backed = Backed::new(&TABLE, backend, |feeds| feeds.running("sensors"), values);
        Rc::new(Self { backed, choice, interval: Cell::default() })
    }

    /// Swaps the backend: tests fake the chips with it.
    pub fn use_backend(&self, backend: Rc<dyn Backend>) {
        if let Some(every) = self.interval.get() {
            backend.set_interval(every);
        }
        self.backed.use_backend(backend);
    }

    fn set_interval(&self, every: Option<Duration>) {
        self.interval.set(every);
        self.backed.backend().set_interval(every.unwrap_or(DEFAULT_INTERVAL));
    }

    fn set_choice(&self, choice: Option<(String, String)>) {
        self.choice.replace(choice);
        self.backed.refresh();
    }
}

enum Setting {
    Interval(Duration),
    Temperature(String, String),
}

/// Checks `services.sensors.<name>` without a service.
pub(super) fn check_option(name: &str, value: &Value) -> Result<(), String> {
    setting(name, value).map(drop)
}

fn setting(name: &str, value: &Value) -> Result<Setting, String> {
    match name {
        "interval" => super::interval(value).map(Setting::Interval),
        "temperature" => {
            let wanted = "{ chip, label }, such as { chip: 'k10temp', label: 'Tctl' }";
            let chip = value.get("chip").as_str().ok_or(wanted)?;
            let label = value.get("label").as_str().ok_or(wanted)?;
            Ok(Setting::Temperature(chip.to_owned(), label.to_owned()))
        }
        _ => Err("not an option".into()),
    }
}

impl Service for SensorsService {
    fn published(&self) -> &Rc<Published> {
        self.backed.published()
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(self.backed.feeds())
    }

    fn reset_option(&self, name: &str) {
        match name {
            "interval" if self.interval.get().is_some() => self.set_interval(None),
            "temperature" if self.choice.borrow().is_some() => self.set_choice(None),
            _ => {}
        }
    }

    fn set_option(&self, name: &str, value: &Value) -> Result<(), String> {
        match setting(name, value)? {
            Setting::Interval(every) => self.set_interval(Some(every)),
            Setting::Temperature(chip, label) => self.set_choice(Some((chip, label))),
        }
        Ok(())
    }
}

// The fields' values in the table's order.
fn values(s: &Snapshot, choice: Option<&(String, String)>) -> Vec<Value> {
    let cpu = cpu_reading(&s.readings, choice);
    vec![
        (!s.readings.is_empty()).into(),
        Value::Array(s.readings.iter().map(reading).collect()),
        cpu.map(|r| Value::from(r.id.as_str())).into(),
        cpu.map(|r| r.value).into(),
    ]
}

// The chosen input when given (and there), else the first known CPU driver's.
fn cpu_reading<'a>(
    readings: &'a [Reading],
    choice: Option<&(String, String)>,
) -> Option<&'a Reading> {
    let temperatures = || readings.iter().filter(|r| r.kind == ReadingKind::Temperature);
    if let Some((chip, label)) = choice {
        return temperatures().find(|r| &r.chip == chip && &r.label == label);
    }
    CPU_SENSORS.iter().find_map(|(chip, label)| {
        temperatures().find(|r| r.chip == *chip && label.is_none_or(|l| r.label == l))
    })
}

fn reading(r: &Reading) -> Value {
    Value::object([
        ("id", r.id.as_str().into()),
        ("chip", r.chip.as_str().into()),
        ("label", r.label.as_str().into()),
        ("kind", r.kind.name().into()),
        ("value", r.value.into()),
        ("high", r.high.into()),
        ("critical", r.critical.into()),
    ])
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::sensors::fake::Fake;
    use crate::testing::typedefs::assert_typedefs_match;

    fn temperature(id: &str, chip: &str, label: &str, value: f64) -> Reading {
        Reading {
            id: id.into(),
            chip: chip.into(),
            label: label.into(),
            kind: ReadingKind::Temperature,
            value,
            high: None,
            critical: Some(100.0),
        }
    }

    fn faked() -> (Rc<SensorsService>, Rc<Fake>) {
        let fake = Rc::new(Fake::default());
        let service = SensorsService::new(fake.clone());
        service.backed.feeds().set_linger(Duration::ZERO);
        fake.set(Snapshot {
            readings: vec![
                temperature("asusec/temp2", "asusec", "CPU", 43.0),
                temperature("k10temp/temp1", "k10temp", "Tctl", 52.0),
                temperature("k10temp/temp3", "k10temp", "Tccd1", 49.0),
            ],
        });
        (service, fake)
    }

    fn value(service: &SensorsService, field: &str) -> Value {
        service.backed.published().values().get(field).clone()
    }

    #[test]
    fn the_cpu_is_the_first_known_driver() {
        let (service, _) = faked();
        assert_eq!(value(&service, "cpu"), Value::from("k10temp/temp1"));
        assert_eq!(value(&service, "temperature"), Value::from(52.0));
        assert_eq!(value(&service, "available"), Value::from(true));
    }

    #[test]
    fn a_chosen_input_wins_and_a_missing_one_is_none() {
        let (service, _) = faked();
        let choose = |chip: &str, label: &str| {
            let v = Value::object([("chip", chip.into()), ("label", label.into())]);
            service.set_option("temperature", &v)
        };
        choose("asusec", "CPU").expect("a choice");
        assert_eq!(value(&service, "temperature"), Value::from(43.0));
        choose("k10temp", "Tdie").expect("a choice");
        assert_eq!(value(&service, "cpu"), Value::Null, "not there: no guess");
        assert!(service.set_option("temperature", &"k10temp".into()).is_err());
    }

    #[test]
    fn no_readings_is_unavailable() {
        let (service, fake) = faked();
        fake.set(Snapshot::default());
        assert_eq!(value(&service, "available"), Value::from(false));
        assert_eq!(value(&service, "temperature"), Value::Null);
    }

    #[test]
    fn the_interval_is_checked_and_reaches_each_backend() {
        let (service, fake) = faked();
        assert!(service.set_option("interval", &0.5.into()).is_err());
        assert!(service.set_option("interval", &1e300.into()).is_err());
        service.set_option("interval", &3i64.into()).expect("an interval");
        assert_eq!(fake.take_requests(), [3.0]);
        let swapped = Rc::new(Fake::default());
        service.use_backend(swapped.clone());
        assert_eq!(swapped.take_requests(), [3.0]);
    }

    #[test]
    fn the_svc_js_typedefs_name_what_it_publishes() {
        let (service, _) = faked();
        assert_typedefs_match(service.backed.published());
    }
}
