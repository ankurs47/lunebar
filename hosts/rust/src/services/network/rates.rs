// The primary link's rates (the `rates` feed): its interface's byte counters, read on the thread
// pool, turned into bytes per second between two readings. A new interface, or a counter that went
// backwards (the interface was reset), starts over.
use std::path::PathBuf;
use std::time::Instant;

use crate::platform::io::pool;

/// One reading of an interface's counters.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Counters {
    pub rx: u64,
    pub tx: u64,
    pub at: Instant,
}

#[derive(Debug, Default)]
pub struct Rates {
    device: Option<String>,
    last: Option<Counters>,
}

impl Rates {
    /// The rates since the last reading of `device`, or `None` for its first reading.
    pub fn next(&mut self, device: &str, now: Counters) -> Option<(f64, f64)> {
        let same = self.device.as_deref() == Some(device);
        let last = self.last.replace(now).filter(|_| same);
        self.device = Some(device.to_owned());
        let last = last.filter(|l| now.rx >= l.rx && now.tx >= l.tx)?;
        let seconds = now.at.duration_since(last.at).as_secs_f64();
        if seconds <= 0.0 {
            return None;
        }
        Some(((now.rx - last.rx) as f64 / seconds, (now.tx - last.tx) as f64 / seconds))
    }

    pub fn reset(&mut self) {
        *self = Self::default();
    }
}

/// Reads `device`'s counters from sysfs on the pool; `None` when it has none (gone, or virtual).
pub async fn read(device: String) -> Option<Counters> {
    pool::run(move || {
        let stat = |name: &str| -> Option<u64> {
            let path: PathBuf = ["/sys/class/net", &device, "statistics", name].iter().collect();
            std::fs::read_to_string(path).ok()?.trim().parse().ok()
        };
        Some(Counters { rx: stat("rx_bytes")?, tx: stat("tx_bytes")?, at: Instant::now() })
    })
    .await
    .ok()
    .flatten()
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::time::Duration;

    fn at(start: Instant, seconds: u64, rx: u64, tx: u64) -> Counters {
        Counters { rx, tx, at: start + Duration::from_secs(seconds) }
    }

    #[test]
    fn rates_are_bytes_per_second_between_readings() {
        let start = Instant::now();
        let mut rates = Rates::default();
        assert_eq!(rates.next("wlan", at(start, 0, 1000, 500)), None, "a first reading");
        assert_eq!(rates.next("wlan", at(start, 2, 3000, 900)), Some((1000.0, 200.0)));
    }

    #[test]
    fn a_new_device_or_a_reset_counter_starts_over() {
        let start = Instant::now();
        let mut rates = Rates::default();
        rates.next("wlan", at(start, 0, 1000, 500));
        assert_eq!(rates.next("eth", at(start, 1, 5000, 500)), None);
        assert_eq!(rates.next("eth", at(start, 2, 10, 10)), None, "went backwards");
        assert_eq!(rates.next("eth", at(start, 3, 110, 20)), Some((100.0, 10.0)));
    }
}
