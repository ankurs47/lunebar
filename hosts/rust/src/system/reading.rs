// One tick of svc.system: what's read on a pool thread (`read`), and how it changes the snapshot
// given the tick before (`update`). Rates (CPU, per core, per process) need two readings.
use std::path::Path;
use std::time::Instant;

use procfs::{Current, CurrentSI, KernelStats, LoadAverage, Meminfo, Uptime};

use super::disks::{self, Disk};
use super::proc::{self, Memory, Times};
use super::processes::{self, Scan};
use super::{Core, HISTORY, Snapshot};

/// What a tick reads besides the totals.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Wanted {
    /// Per-core usage and clocks.
    pub cores: bool,
    pub disks: bool,
    pub processes: bool,
    pub model: bool,
}

/// One tick's raw values.
#[derive(Clone, Debug, PartialEq)]
pub struct Reading {
    pub at: Instant,
    pub total: Option<Times>,
    /// `(number, times)` per online core.
    pub cores: Vec<(u32, Times)>,
    /// Hz per core, in `cores`' order; empty unless asked for.
    pub frequencies: Vec<Option<f64>>,
    pub memory: Option<Memory>,
    pub load: Option<[f64; 3]>,
    pub uptime: Option<f64>,
    pub model: Option<String>,
    pub disks: Option<Vec<Disk>>,
    pub processes: Option<Scan>,
}

#[cfg(test)]
impl Reading {
    pub fn empty(at: Instant) -> Self {
        Self {
            at,
            total: None,
            cores: Vec::new(),
            frequencies: Vec::new(),
            memory: None,
            load: None,
            uptime: None,
            model: None,
            disks: None,
            processes: None,
        }
    }
}

const CPUS: &str = "/sys/devices/system/cpu";

/// Reads what `wanted` asks for, besides the totals. Blocking: call it on the pool.
pub fn read(wanted: Wanted) -> Reading {
    let stats = KernelStats::current().ok();
    let cores = numbered(stats.as_ref());
    Reading {
        at: Instant::now(),
        total: stats.as_ref().map(|s| Times::of(&s.total)),
        frequencies: if wanted.cores {
            cores.iter().map(|&(n, _)| frequency(n)).collect()
        } else {
            Vec::new()
        },
        cores,
        memory: Meminfo::current().ok().as_ref().and_then(proc::memory),
        load: LoadAverage::current().ok().as_ref().map(proc::load),
        uptime: Uptime::current().ok().map(|u| u.uptime),
        model: wanted.model.then(read_model).flatten(),
        disks: wanted.disks.then(read_disks),
        processes: wanted.processes.then(|| processes::scan(Path::new("/proc"))),
    }
}

// /proc/stat lists the online cores in order, unnumbered; the online list numbers them, so a core
// taken offline doesn't shift the rest. Numbered from 0 when the two disagree.
fn numbered(stats: Option<&KernelStats>) -> Vec<(u32, Times)> {
    let Some(stats) = stats else { return Vec::new() };
    let times = stats.cpu_time.iter().map(Times::of);
    let online = std::fs::read_to_string(format!("{CPUS}/online")).map(|t| proc::online(&t));
    match online {
        Ok(numbers) if numbers.len() == stats.cpu_time.len() => {
            numbers.into_iter().zip(times).collect()
        }
        _ => (0..).zip(times).collect(),
    }
}

// The core's clock from cpufreq, which reports kHz.
fn frequency(core: u32) -> Option<f64> {
    let text =
        std::fs::read_to_string(format!("{CPUS}/cpu{core}/cpufreq/scaling_cur_freq")).ok()?;
    text.trim().parse::<f64>().ok().map(|khz| khz * 1000.0)
}

// x86's `model name`, its padding (older Intel names have runs of spaces) made single; ARM kernels
// name no CPU, so `None` there.
fn read_model() -> Option<String> {
    let info = procfs::CpuInfo::current().ok()?;
    let name = info.model_name(0)?.split_whitespace().collect::<Vec<_>>().join(" ");
    Some(name).filter(|n| !n.is_empty())
}

fn read_disks() -> Vec<Disk> {
    let table = std::fs::read_to_string("/proc/self/mounts").unwrap_or_default();
    disks::mounts(&table).iter().filter_map(disks::sizes).collect()
}

/// The system's units for process times and memory.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Units {
    pub ticks_per_second: u64,
    pub page: u64,
}

/// Changes `s` by the reading `now`, after `before` (the last tick's, `None` on a start). What
/// `now` didn't read keeps its last value.
pub fn update(s: &mut Snapshot, before: Option<&Reading>, now: &Reading, units: Units) {
    s.available = now.total.is_some();
    // A tick with no rate yet (a start, a tick with no time passed) keeps the last one.
    let cpu = before.and_then(|b| proc::usage(b.total?, now.total?));
    keep(&mut s.cpu, cpu);
    if let Some(cpu) = cpu {
        s.cpu_history.push(cpu);
        let over = s.cpu_history.len().saturating_sub(HISTORY);
        s.cpu_history.drain(..over);
    }
    if !now.cores.is_empty() {
        s.threads = u32::try_from(now.cores.len()).ok();
    }
    keep(&mut s.memory, now.memory);
    keep(&mut s.load, now.load);
    keep(&mut s.uptime, now.uptime);
    keep(&mut s.cpu_model, now.model.clone());
    if !now.frequencies.is_empty() {
        s.cores = cores(before, now);
        s.cpu_frequency = average(now.frequencies.iter().flatten().copied());
    }
    if let Some(disks) = &now.disks {
        s.disks = disks.clone();
    }
    if let (Some(b), Some(n)) =
        (before.and_then(|b| b.processes.as_ref().map(|p| (b.at, p))), &now.processes)
    {
        let seconds = now.at.duration_since(b.0).as_secs_f64();
        s.processes = processes::busiest(b.1, n, seconds, units.ticks_per_second, units.page);
    }
}

fn keep<T>(slot: &mut Option<T>, new: Option<T>) {
    if new.is_some() {
        *slot = new;
    }
}

// Each core's usage against the same-numbered core before, with its clock.
fn cores(before: Option<&Reading>, now: &Reading) -> Vec<Core> {
    let earlier = |n: u32| before?.cores.iter().find(|(m, _)| *m == n).map(|(_, t)| *t);
    now.cores
        .iter()
        .zip(now.frequencies.iter().chain(std::iter::repeat(&None)))
        .map(|(&(n, times), &frequency)| Core {
            id: format!("cpu{n}"),
            usage: earlier(n).and_then(|b| proc::usage(b, times)),
            frequency,
        })
        .collect()
}

fn average(values: impl Iterator<Item = f64>) -> Option<f64> {
    let (sum, count) = values.fold((0.0, 0u32), |(s, c), v| (s + v, c + 1));
    (count > 0).then(|| sum / f64::from(count))
}

#[cfg(test)]
mod tests {
    use std::time::Duration;

    use super::*;
    use crate::system::processes::Sample;

    const UNITS: Units = Units { ticks_per_second: 100, page: 4096 };

    fn reading(at: Instant, busy: u64) -> Reading {
        let times = |total, idle| Times { total, idle };
        Reading {
            total: Some(times(1000 + busy * 2, 500)),
            cores: vec![(0, times(500 + busy, 250)), (2, times(500 + busy, 250))],
            memory: Some(Memory { total: 100, available: 40, ..Memory::default() }),
            ..Reading::empty(at)
        }
    }

    #[test]
    fn cpu_needs_two_readings_then_joins_the_history() {
        let start = Instant::now();
        let mut s = Snapshot::default();
        update(&mut s, None, &reading(start, 0), UNITS);
        assert!(s.available);
        assert_eq!((s.cpu, s.cpu_history.len(), s.threads), (None, 0, Some(2)));
        update(&mut s, Some(&reading(start, 0)), &reading(start, 100), UNITS);
        assert_eq!(s.cpu, Some(100.0));
        assert_eq!(s.cpu_history, [100.0]);
    }

    #[test]
    fn a_tick_without_a_rate_keeps_the_last_cpu() {
        let start = Instant::now();
        let mut s = Snapshot { cpu: Some(40.0), ..Snapshot::default() };
        update(&mut s, None, &reading(start, 0), UNITS);
        assert_eq!((s.cpu, s.cpu_history.len()), (Some(40.0), 0), "kept, not added again");
    }

    #[test]
    fn the_history_keeps_the_last_sixty() {
        let start = Instant::now();
        let mut s = Snapshot::default();
        for i in 0..70 {
            update(&mut s, Some(&reading(start, i)), &reading(start, i + 1), UNITS);
        }
        assert_eq!(s.cpu_history.len(), HISTORY);
    }

    #[test]
    fn cores_are_numbered_and_compared_number_to_number() {
        let start = Instant::now();
        let mut now = reading(start, 50);
        now.frequencies = vec![Some(3.0e9), None];
        let mut s = Snapshot::default();
        update(&mut s, Some(&reading(start, 0)), &now, UNITS);
        let ids: Vec<&str> = s.cores.iter().map(|c| c.id.as_str()).collect();
        assert_eq!(ids, ["cpu0", "cpu2"]);
        assert_eq!(s.cores[0].usage, Some(100.0));
        assert_eq!((s.cores[0].frequency, s.cores[1].frequency), (Some(3.0e9), None));
        assert_eq!(s.cpu_frequency, Some(3.0e9), "the average of those known");
    }

    #[test]
    fn what_a_tick_skips_keeps_its_last_value() {
        let start = Instant::now();
        let mut s = Snapshot { cores: vec![Core::default()], ..Snapshot::default() };
        s.disks = vec![Disk::default()];
        let mut gone = Reading::empty(start);
        gone.uptime = Some(5.0);
        update(&mut s, None, &gone, UNITS);
        assert!(!s.available, "no /proc/stat");
        assert_eq!((s.cores.len(), s.disks.len(), s.uptime), (1, 1, Some(5.0)));
    }

    #[test]
    fn processes_need_a_scan_before() {
        let start = Instant::now();
        let scan = |ticks| Scan::from([(1, Sample { name: "a".into(), ticks, pages: 1 })]);
        let mut before = reading(start, 0);
        before.processes = Some(scan(0));
        let mut now = reading(start + Duration::from_secs(2), 0);
        now.processes = Some(scan(100));
        let mut s = Snapshot::default();
        update(&mut s, None, &before, UNITS);
        assert!(s.processes.is_empty(), "one scan");
        update(&mut s, Some(&before), &now, UNITS);
        assert_eq!((s.processes[0].cpu, s.processes[0].memory), (50.0, 4096));
    }
}
