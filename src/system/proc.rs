// What svc.system takes from procfs' parsed /proc files (services.md, "system is what every Linux
// machine has"): CPU times as totals to compare, memory in bytes, the model's name, and which
// cores are online, which numbers the per-core lines /proc/stat lists in order.
use procfs::{CpuTime, LoadAverage, Meminfo};

/// A CPU's time so far: all of it, and the part idle, in ticks.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Times {
    pub total: u64,
    pub idle: u64,
}

impl Times {
    /// Older kernels leave out the later columns. `guest` is counted in `user` already.
    pub fn of(t: &CpuTime) -> Self {
        let more = [t.iowait, t.irq, t.softirq, t.steal].iter().flatten().sum::<u64>();
        // iowait counts as idle: the core waits, it doesn't work.
        let idle = t.idle + t.iowait.unwrap_or(0);
        Self { total: t.user + t.nice + t.system + t.idle + more, idle }
    }
}

/// Percent busy between two readings; `None` when no time passed or the counters went back (a
/// core taken offline and brought back).
pub fn usage(before: Times, after: Times) -> Option<f64> {
    let total = after.total.checked_sub(before.total).filter(|&t| t > 0)?;
    let idle = after.idle.checked_sub(before.idle)?.min(total);
    Some((total - idle) as f64 * 100.0 / total as f64)
}

/// Memory in bytes.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Memory {
    pub total: u64,
    pub available: u64,
    /// The page cache and buffers: used, but given back under pressure.
    pub cached: u64,
    pub swap_total: u64,
    pub swap_free: u64,
}

/// `None` before Linux 3.14, which has no `MemAvailable`.
pub fn memory(m: &Meminfo) -> Option<Memory> {
    Some(Memory {
        total: m.mem_total,
        available: m.mem_available?,
        cached: m.cached + m.buffers,
        swap_total: m.swap_total,
        swap_free: m.swap_free,
    })
}

pub fn load(l: &LoadAverage) -> [f64; 3] {
    [l.one, l.five, l.fifteen].map(f64::from)
}

/// The CPU's name from /proc/cpuinfo's text: x86's per-core `model name`, else an ARM board's
/// `Model` or `Hardware`, with runs of spaces made one. Not procfs' `CpuInfo`: it drops the block
/// after the cores, where ARM boards write theirs, and asserts on an empty file.
pub fn cpu_model(cpuinfo: &str) -> Option<String> {
    ["model name", "Model", "Hardware"].iter().find_map(|key| {
        let line = cpuinfo.lines().find(|l| l.split(':').next().map(str::trim) == Some(key))?;
        let value = line.split_once(':')?.1.split_whitespace().collect::<Vec<_>>().join(" ");
        Some(value).filter(|v| !v.is_empty())
    })
}

/// The online cores' numbers from /sys/devices/system/cpu/online: `0-3,6` is 0, 1, 2, 3, 6.
pub fn online(list: &str) -> Vec<u32> {
    let range = |part: &str| -> Option<std::ops::RangeInclusive<u32>> {
        let (from, to) = part.split_once('-').unwrap_or((part, part));
        Some(from.parse().ok()?..=to.parse().ok()?)
    };
    list.trim().split(',').filter_map(range).flatten().collect()
}

#[cfg(test)]
mod tests {
    use std::io::Cursor;

    use procfs::{ExplicitSystemInfo, FromBufRead, FromBufReadSI, FromRead, KernelStats};

    use super::*;

    const SYSTEM: ExplicitSystemInfo = ExplicitSystemInfo {
        boot_time_secs: 0,
        ticks_per_second: 100,
        page_size: 4096,
        is_little_endian: true,
    };

    // With the lines procfs requires, which every kernel writes.
    fn stats(cpu_lines: &str) -> KernelStats {
        let text = format!("{cpu_lines}ctxt 1\nbtime 1\nprocesses 1\n");
        KernelStats::from_buf_read(Cursor::new(text), &SYSTEM).expect("parsed")
    }

    #[test]
    fn times_count_iowait_as_idle() {
        let s = stats("cpu  100 0 50 800 50 0 0 0 0 0\ncpu0 100 0 50 800 50 0 0 0 0 0\nbtime 1\n");
        assert_eq!(Times::of(&s.total), Times { total: 1000, idle: 850 });
        assert_eq!(s.cpu_time.len(), 1);
    }

    #[test]
    fn an_old_kernels_four_columns_are_enough() {
        let s = stats("cpu 10 0 10 80\ncpu0 10 0 10 80\nbtime 1\n");
        assert_eq!(Times::of(&s.total), Times { total: 100, idle: 80 });
    }

    #[test]
    fn usage_is_the_busy_share_between_readings() {
        let before = Times { total: 1000, idle: 850 };
        assert_eq!(usage(before, Times { total: 1100, idle: 875 }), Some(75.0));
        assert_eq!(usage(before, before), None, "no time passed");
        assert_eq!(usage(before, Times { total: 10, idle: 5 }), None, "went back");
    }

    const MEMINFO: &str = "MemTotal: 32000000 kB\nMemFree: 1000000 kB\nMemAvailable: 20000000 kB\n\
        Buffers: 100000 kB\nCached: 6000000 kB\nSwapCached: 0 kB\nActive: 0 kB\nInactive: 0 kB\n\
        SwapTotal: 8000000 kB\nSwapFree: 7600000 kB\nDirty: 0 kB\nWriteback: 0 kB\n\
        Mapped: 0 kB\nShmem: 0 kB\nSlab: 0 kB\nCommitLimit: 0 kB\nCommitted_AS: 0 kB\n\
        VmallocTotal: 0 kB\nVmallocUsed: 0 kB\nVmallocChunk: 0 kB\n";

    #[test]
    fn memory_is_in_bytes_with_cache_and_buffers() {
        let m = memory(&Meminfo::from_buf_read(Cursor::new(MEMINFO)).expect("parsed"));
        let m = m.expect("has MemAvailable");
        assert_eq!((m.total, m.available), (32_000_000 * 1024, 20_000_000 * 1024));
        assert_eq!(m.cached, 6_100_000 * 1024);
        assert_eq!((m.swap_total, m.swap_free), (8_000_000 * 1024, 7_600_000 * 1024));
    }

    #[test]
    fn memory_needs_mem_available() {
        let old = MEMINFO.replace("MemAvailable: 20000000 kB\n", "");
        let parsed = Meminfo::from_buf_read(Cursor::new(old)).expect("parsed");
        assert_eq!(memory(&parsed), None);
    }

    #[test]
    fn load_averages() {
        let l = LoadAverage::from_read(Cursor::new("1.5 1.25 1.0 2/1234 5678\n")).expect("parsed");
        assert_eq!(load(&l), [1.5, 1.25, 1.0]);
    }

    #[test]
    fn the_model_is_x86s_name_or_arms() {
        let x86 = "processor\t: 0\nmodel name\t: AMD Ryzen 7 3700X   8-Core Processor\n\n";
        assert_eq!(cpu_model(x86).as_deref(), Some("AMD Ryzen 7 3700X 8-Core Processor"));
        let pi = "processor\t: 0\nBogoMIPS\t: 108.00\n\nModel\t\t: Raspberry Pi 4 Model B\n";
        assert_eq!(cpu_model(pi).as_deref(), Some("Raspberry Pi 4 Model B"));
        assert_eq!(cpu_model("processor\t: 0\n\n"), None);
        assert_eq!(cpu_model(""), None);
    }

    #[test]
    fn online_cores_from_ranges() {
        assert_eq!(online("0-3,6\n"), [0, 1, 2, 3, 6]);
        assert_eq!(online("0\n"), [0]);
        assert_eq!(online(""), Vec::<u32>::new());
    }
}
