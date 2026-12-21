// A system backend for tests and `lunebar --test`: the test sets the readings and reads back which
// feeds are followed. `set_interval` is recorded.
use std::time::Duration;

use super::{Backend, Core, Disk, Follow, Memory, Process, Snapshot};
use crate::services::core::source::FakeSource;
use crate::value::Value;

/// Its requests are the intervals set, in seconds.
pub type Fake = FakeSource<Snapshot, Follow, f64>;

impl Backend for Fake {
    fn set_interval(&self, every: Duration) {
        self.record(every.as_secs_f64());
    }
}

/// A snapshot from a test's plain object, with the field names of `Snapshot`; `memory` is
/// `{ total, available, cached, swap_total, swap_free }`, `load` an array of three.
pub fn snapshot_of(v: &Value) -> Snapshot {
    let number = |key| v.get(key).as_f64();
    let load = v.get("load").items();
    Snapshot {
        available: v.get("available").as_bool().unwrap_or(true),
        cpu: number("cpu"),
        cpu_history: v.get("cpu_history").items().iter().filter_map(Value::as_f64).collect(),
        cpu_model: v.string("cpu_model"),
        threads: number("threads").map(|t| t as u32),
        memory: Some(v.get("memory")).filter(|m| !m.is_null()).map(memory_of),
        load: (load.len() == 3).then(|| [0, 1, 2].map(|i| load[i].as_f64().unwrap_or(0.0))),
        uptime: number("uptime"),
        cores: v.get("cores").items().iter().map(core_of).collect(),
        cpu_frequency: number("cpu_frequency"),
        disks: v.get("disks").items().iter().map(disk_of).collect(),
        processes: v.get("processes").items().iter().map(process_of).collect(),
    }
}

fn bytes(v: &Value, key: &str) -> u64 {
    v.get(key).as_f64().map_or(0, |n| n as u64)
}

fn memory_of(v: &Value) -> Memory {
    Memory {
        total: bytes(v, "total"),
        available: bytes(v, "available"),
        cached: bytes(v, "cached"),
        swap_total: bytes(v, "swap_total"),
        swap_free: bytes(v, "swap_free"),
    }
}

fn core_of(v: &Value) -> Core {
    Core {
        id: v.string("id").unwrap_or_default(),
        usage: v.get("usage").as_f64(),
        frequency: v.get("frequency").as_f64(),
    }
}

fn disk_of(v: &Value) -> Disk {
    Disk {
        mount: v.string("mount").unwrap_or_default(),
        device: v.string("device").unwrap_or_default(),
        fs: v.string("fs").unwrap_or_default(),
        total: bytes(v, "total"),
        used: bytes(v, "used"),
        available: bytes(v, "available"),
    }
}

fn process_of(v: &Value) -> Process {
    Process {
        pid: v.get("pid").as_f64().map_or(0, |p| p as u32),
        name: v.string("name").unwrap_or_default(),
        cpu: v.get("cpu").as_f64().unwrap_or(0.0),
        memory: bytes(v, "memory"),
    }
}
