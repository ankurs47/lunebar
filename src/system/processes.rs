// The busiest processes (services.md, `processes`): every /proc/<pid>/stat read on a tick
// (procfs parses them), their CPU time compared with the tick before. Only while read: a scan
// opens a file per process.
use std::collections::HashMap;
use std::path::Path;

/// One process as one scan saw it.
#[derive(Clone, Debug, PartialEq)]
pub struct Sample {
    pub name: String,
    /// User and system time, in clock ticks.
    pub ticks: u64,
    /// Resident memory, in pages.
    pub pages: u64,
}

/// A scan: each process by pid.
pub type Scan = HashMap<u32, Sample>;

/// A process as the service lists it.
#[derive(Clone, Debug, PartialEq)]
pub struct Process {
    pub pid: u32,
    pub name: String,
    /// Percent of one core over the last tick: 200 is two cores' worth.
    pub cpu: f64,
    /// Resident memory, in bytes.
    pub memory: u64,
}

/// How many processes the service lists.
pub const LISTED: usize = 5;

/// Every process under `proc`; one that exits during the scan is skipped.
pub fn scan(proc: &Path) -> Scan {
    let Ok(all) = procfs::process::all_processes_with_root(proc) else { return Scan::new() };
    all.filter_map(|p| {
        let stat = p.ok()?.stat().ok()?;
        let pid = u32::try_from(stat.pid).ok()?;
        Some((pid, Sample { name: stat.comm, ticks: stat.utime + stat.stime, pages: stat.rss }))
    })
    .collect()
}

/// The `LISTED` busiest between two scans `seconds` apart, by CPU then memory. A pid seen with
/// another name before was reused, and its time counts from this scan.
pub fn busiest(
    before: &Scan,
    after: &Scan,
    seconds: f64,
    ticks_per_second: u64,
    page: u64,
) -> Vec<Process> {
    let mut found: Vec<Process> = after
        .iter()
        .map(|(&pid, s)| {
            let start = before.get(&pid).filter(|b| b.name == s.name).map_or(s.ticks, |b| b.ticks);
            let used = s.ticks.saturating_sub(start) as f64 / ticks_per_second as f64;
            let cpu = if seconds > 0.0 { used / seconds * 100.0 } else { 0.0 };
            Process { pid, name: s.name.clone(), cpu, memory: s.pages * page }
        })
        .collect();
    found.sort_by(|a, b| b.cpu.total_cmp(&a.cpu).then(b.memory.cmp(&a.memory)));
    found.truncate(LISTED);
    found
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample(name: &str, ticks: u64, pages: u64) -> Sample {
        Sample { name: name.into(), ticks, pages }
    }

    #[test]
    fn the_busiest_by_cpu_over_the_tick() {
        let before = Scan::from([(1, sample("a", 100, 10)), (2, sample("b", 100, 10))]);
        let after = Scan::from([
            (1, sample("a", 150, 10)),
            (2, sample("b", 300, 10)),
            (3, sample("new", 40, 99)),
        ]);
        let found = busiest(&before, &after, 2.0, 100, 4096);
        let named: Vec<(&str, f64)> = found.iter().map(|p| (p.name.as_str(), p.cpu)).collect();
        assert_eq!(named, [("b", 100.0), ("a", 25.0), ("new", 0.0)], "new counts from now");
        assert_eq!(found[2].memory, 99 * 4096);
    }

    #[test]
    fn a_reused_pid_starts_over_and_the_list_is_short() {
        let before = Scan::from([(7, sample("old", 0, 0))]);
        let after = Scan::from([(7, sample("other", 500, 0))]);
        assert_eq!(busiest(&before, &after, 1.0, 100, 4096)[0].cpu, 0.0);
        let many: Scan = (0..20).map(|pid| (pid, sample("p", u64::from(pid), 0))).collect();
        assert_eq!(busiest(&Scan::new(), &many, 1.0, 100, 4096).len(), LISTED);
    }

    #[test]
    fn this_process_is_found() {
        let found = scan(Path::new("/proc"));
        assert!(found.contains_key(&std::process::id()));
    }
}
