// Plain functions behind host calls: blocking work for the thread pool, and small probes.
use std::time::Duration;

use gtk::glib;

/// Blocking work by name, run on a worker thread.
pub fn run(kind: &str, arg: &str) -> Result<String, String> {
    match kind {
        "read" => std::fs::read_to_string(arg).map_err(|e| format!("{arg}: {e}")),
        "sleep" => {
            let ms = arg.parse().map_err(|_| format!("bad sleep: {arg}"))?;
            std::thread::sleep(Duration::from_millis(ms));
            Ok(arg.into())
        }
        "thread" => Ok(thread_id()),
        _ => Err(format!("unknown work: {kind}")),
    }
}

pub fn thread_id() -> String {
    format!("{:?}", std::thread::current().id())
}

pub fn now(format: &str) -> String {
    glib::DateTime::now_local()
        .and_then(|t| t.format(format))
        .map(String::from)
        .unwrap_or_default()
}

pub fn pss_kb() -> u32 {
    let rollup = std::fs::read_to_string("/proc/self/smaps_rollup").unwrap_or_default();
    let line = rollup.lines().find(|l| l.starts_with("Pss:"));
    let kb = line.and_then(|l| l.split_whitespace().nth(1));
    kb.and_then(|n| n.parse().ok()).unwrap_or(0)
}
