// `svc.system` (services.md): the machine's load. `totals` is what a bar shows (CPU, memory, swap,
// load, uptime, the CPU history), `details` what a dropdown adds (cores, clock, disks), and
// `processes` the busiest, scanned only while read. Memory and swap are live records.
use std::cell::Cell;
use std::rc::Rc;
use std::time::Duration;

use super::Service;
use super::backed::Backed;
use super::feeds::Feeds;
use super::published::Published;
use super::table::{Field, Kind, Table};
use crate::engine::Value;
use crate::system::{Backend, Core, DEFAULT_INTERVAL, Disk, Follow, Memory, Process, Snapshot};

static TABLE: Table = Table {
    name: "system",
    fields: &[
        Field::new("available", Kind::Value).feed("totals"),
        Field::new("cpu", Kind::Value).feed("totals"),
        Field::new("cpu_history", Kind::Value).feed("totals"),
        Field::new("cpu_model", Kind::Value).feed("totals"),
        Field::new("threads", Kind::Value).feed("totals"),
        Field::new("memory", Kind::Record).feed("totals"),
        Field::new("swap", Kind::Record).feed("totals"),
        Field::new("load", Kind::Value).feed("totals"),
        Field::new("uptime", Kind::Value).feed("totals"),
        Field::new("interval", Kind::Value).feed("totals"),
        Field::new("cores", Kind::List).feed("details"),
        Field::new("cpu_frequency", Kind::Value).feed("details"),
        Field::new("disks", Kind::List).feed("details"),
        Field::new("processes", Kind::List).feed("processes"),
    ],
    ..Table::NONE
};

pub struct SystemService {
    backed: Rc<Backed<dyn Backend>>,
    /// `services.system.interval`, told to each backend; none until set.
    set: Cell<Option<Duration>>,
    /// What's read by: `set`, else the default. Published, so a history can name its span.
    interval: Rc<Cell<Duration>>,
}

impl SystemService {
    pub fn new(backend: Rc<dyn Backend>) -> Rc<Self> {
        let interval = Rc::new(Cell::new(DEFAULT_INTERVAL));
        let every = interval.clone();
        let values = move |s: &Snapshot| values(s, every.get());
        Rc::new(Self {
            backed: Backed::new(&TABLE, backend, follow_of, values),
            set: Cell::default(),
            interval,
        })
    }

    /// Swaps the backend: tests fake the readings with it.
    pub fn use_backend(&self, backend: Rc<dyn Backend>) {
        if let Some(every) = self.set.get() {
            backend.set_interval(every);
        }
        self.backed.use_backend(backend);
    }
}

impl Service for SystemService {
    fn published(&self) -> &Rc<Published> {
        self.backed.published()
    }

    fn feeds(&self) -> Option<&Rc<Feeds>> {
        Some(self.backed.feeds())
    }

    fn reset_option(&self, _: &str) {
        if self.set.take().is_none() {
            return;
        }
        self.interval.set(DEFAULT_INTERVAL);
        self.backed.backend().set_interval(DEFAULT_INTERVAL);
        self.backed.refresh();
    }

    fn set_option(&self, name: &str, value: &Value) -> Result<(), String> {
        let every = check_option_value(name, value)?;
        self.set.set(Some(every));
        self.interval.set(every);
        self.backed.backend().set_interval(every);
        self.backed.refresh();
        Ok(())
    }
}

/// Checks `services.system.<name>` without a service.
pub(super) fn check_option(name: &str, value: &Value) -> Result<(), String> {
    check_option_value(name, value).map(drop)
}

fn check_option_value(name: &str, value: &Value) -> Result<Duration, String> {
    match name {
        "interval" => super::interval(value),
        _ => Err("not an option".into()),
    }
}

fn follow_of(feeds: &Feeds) -> Follow {
    Follow {
        totals: feeds.running("totals"),
        details: feeds.running("details"),
        processes: feeds.running("processes"),
    }
}

// The fields' values in the table's order.
fn values(s: &Snapshot, interval: Duration) -> Vec<Value> {
    let total = s.memory.map(|m| m.total);
    vec![
        s.available.into(),
        s.cpu.into(),
        s.cpu_history.clone().into(),
        s.cpu_model.clone().into(),
        s.threads.into(),
        memory(s.memory),
        swap(s.memory),
        s.load.map(|l| Value::from(l.to_vec())).into(),
        s.uptime.into(),
        interval.as_secs_f64().into(),
        Value::Array(s.cores.iter().map(core).collect()),
        s.cpu_frequency.into(),
        Value::Array(s.disks.iter().map(disk).collect()),
        Value::Array(s.processes.iter().map(|p| process(p, total)).collect()),
    ]
}

fn percent(part: u64, whole: u64) -> Value {
    (whole > 0).then(|| part as f64 * 100.0 / whole as f64).into()
}

// Bytes as a JS number: exact up to 8 PiB.
fn bytes(n: u64) -> Value {
    Value::from(n as f64)
}

// Used is what isn't available: the cache counts as free, as `free`'s "available" does.
fn memory(m: Option<Memory>) -> Value {
    let Some(m) = m else {
        return record(&["total", "used", "available", "cached", "percent"]);
    };
    let used = m.total.saturating_sub(m.available);
    Value::object([
        ("total", bytes(m.total)),
        ("used", bytes(used)),
        ("available", bytes(m.available)),
        ("cached", bytes(m.cached)),
        ("percent", percent(used, m.total)),
    ])
}

// No swap is a total of 0 and a `null` percent, never 0%.
fn swap(m: Option<Memory>) -> Value {
    let Some(m) = m else { return record(&["total", "used", "percent"]) };
    let used = m.swap_total.saturating_sub(m.swap_free);
    Value::object([
        ("total", bytes(m.swap_total)),
        ("used", bytes(used)),
        ("percent", percent(used, m.swap_total)),
    ])
}

// A record's keys, all `null`: not read yet.
fn record(keys: &[&'static str]) -> Value {
    Value::object(keys.iter().map(|&k| (k, Value::Null)))
}

fn core(c: &Core) -> Value {
    Value::object([
        ("id", c.id.as_str().into()),
        ("usage", c.usage.into()),
        ("frequency", c.frequency.into()),
    ])
}

fn disk(d: &Disk) -> Value {
    Value::object([
        ("id", d.mount.as_str().into()),
        ("mount", d.mount.as_str().into()),
        ("device", d.device.as_str().into()),
        ("fs", d.fs.as_str().into()),
        ("total", bytes(d.total)),
        ("used", bytes(d.used)),
        ("available", bytes(d.available)),
        ("percent", percent(d.used, d.used.saturating_add(d.available))),
    ])
}

fn process(p: &Process, total: Option<u64>) -> Value {
    Value::object([
        ("id", p.pid.into()),
        ("name", p.name.as_str().into()),
        ("cpu", p.cpu.into()),
        ("memory", bytes(p.memory)),
        ("memory_percent", total.map_or(Value::Null, |t| percent(p.memory, t))),
    ])
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::system::fake::Fake;
    use crate::testing::typedefs::assert_typedefs_match;

    fn snapshot() -> Snapshot {
        Snapshot {
            available: true,
            cpu: Some(23.0),
            cpu_history: vec![20.0, 23.0],
            cpu_model: Some("AMD Ryzen 7 3700X".into()),
            threads: Some(16),
            memory: Some(Memory {
                total: 1000,
                available: 640,
                cached: 200,
                swap_total: 0,
                swap_free: 0,
            }),
            load: Some([1.5, 1.25, 1.0]),
            uptime: Some(60.0),
            cores: vec![Core { id: "cpu0".into(), usage: Some(10.0), frequency: None }],
            cpu_frequency: None,
            disks: vec![Disk {
                mount: "/".into(),
                device: "/dev/nvme0n1p3".into(),
                fs: "btrfs".into(),
                total: 1000,
                used: 580,
                available: 380,
            }],
            processes: vec![Process { pid: 42, name: "firefox".into(), cpu: 18.4, memory: 62 }],
        }
    }

    fn faked() -> (Rc<SystemService>, Rc<Fake>) {
        let fake = Rc::new(Fake::default());
        let service = SystemService::new(fake.clone());
        service.backed.feeds().set_linger(Duration::ZERO);
        fake.set(snapshot());
        (service, fake)
    }

    #[test]
    fn memory_is_a_record_and_no_swap_has_no_percent() {
        let (service, _) = faked();
        let values = service.backed.published().values();
        let memory = values.get("memory");
        assert_eq!(*memory.get("used"), Value::from(360.0));
        assert_eq!(*memory.get("percent"), Value::from(36.0));
        assert_eq!(*values.get("swap").get("total"), Value::from(0.0));
        assert_eq!(*values.get("swap").get("percent"), Value::Null);
        assert_eq!(*values.get("load"), Value::from(vec![1.5, 1.25, 1.0]));
    }

    #[test]
    fn before_a_reading_records_keep_their_keys() {
        let service = SystemService::new(Rc::new(Fake::default()));
        let values = service.backed.published().values();
        assert_eq!(*values.get("memory").get("percent"), Value::Null);
        assert_eq!(*values.get("swap").get("used"), Value::Null);
        assert_eq!(*values.get("cpu"), Value::Null);
    }

    #[test]
    fn disks_and_processes_have_their_shares() {
        let (service, _) = faked();
        let values = service.backed.published().values();
        let Value::Array(disks) = values.get("disks") else { panic!("a list") };
        // Of what's usable: the root reserve isn't counted as free or as used.
        assert_eq!(*disks[0].get("percent"), Value::from(580.0 * 100.0 / 960.0));
        let Value::Array(processes) = values.get("processes") else { panic!("a list") };
        assert_eq!(*processes[0].get("id"), Value::from(42u32));
        assert_eq!(*processes[0].get("memory_percent"), Value::from(6.2));
    }

    #[test]
    fn each_feed_follows_its_part() {
        let (service, fake) = faked();
        let feeds = service.backed.feeds();
        let totals = feeds.acquire("totals");
        assert_eq!(fake.following(), Follow { totals: true, ..Follow::default() });
        let processes = feeds.acquire("processes");
        assert_eq!(fake.following(), Follow { totals: true, details: false, processes: true });
        drop((totals, processes));
        assert_eq!(fake.following(), Follow::default());
    }

    #[test]
    fn the_interval_is_checked_and_reaches_each_backend() {
        let (service, fake) = faked();
        assert!(service.set_option("interval", &0.5.into()).is_err());
        assert!(service.set_option("interval", &"2".into()).is_err());
        assert!(service.set_option("interval", &1e300.into()).is_err(), "no panic");
        assert!(service.set_option("interval", &f64::NAN.into()).is_err());
        let published = || service.backed.published().values().get("interval").clone();
        assert_eq!(published(), Value::from(2.0), "the default, before any is set");
        service.set_option("interval", &5i64.into()).expect("an interval");
        assert_eq!(fake.take_requests(), [5.0]);
        assert_eq!(published(), Value::from(5.0));
        let swapped = Rc::new(Fake::default());
        service.use_backend(swapped.clone());
        assert_eq!(swapped.take_requests(), [5.0], "a new backend is told");
    }

    #[test]
    fn the_svc_js_typedefs_name_what_it_publishes() {
        let (service, _) = faked();
        assert_typedefs_match(service.backed.published());
    }
}
