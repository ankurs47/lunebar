// The networks feed, a scan now and every 10 s, and the rates feed, the primary link's counters
// each second, each running while followed.
use std::rc::Weak;
use std::time::Duration;

use super::super::rates;
use super::NetworkManager;
use super::requests;
use crate::platform::guard::Task;

const SCAN_EVERY: Duration = Duration::from_secs(10);
const RATES_EVERY: Duration = Duration::from_secs(1);

impl NetworkManager {
    // A scan now and every 10 s while the networks feed runs.
    pub(super) fn follow_networks(&self, on: bool) {
        let weak = self.weak.clone();
        self.session(|s| {
            s.scan_timer.stop();
            // The first scan goes once the Wi-Fi devices are followed (refresh), which may be later.
            s.first_scan.set(on);
            if on {
                s.scan_timer.every(SCAN_EVERY, move || requests::request_scans(&weak));
            }
        });
        self.scan_if_due();
    }

    pub(super) fn scan_if_due(&self) {
        let due = self.session(|s| s.first_scan.get()) == Some(true);
        if due && !self.kinds.wireless.paths().is_empty() {
            self.session(|s| s.first_scan.set(false));
            requests::request_scans(&self.weak);
        }
    }

    // A reading now, for a baseline, and each second while the rates feed runs; stopped, the
    // counting starts over, so a reopened dropdown doesn't average over the time it was closed.
    pub(super) fn follow_rates(&self, on: bool) {
        self.session(|s| {
            s.rates_timer.stop();
            s.rates_read.take();
        });
        self.rates.borrow_mut().reset();
        if on {
            count_rates(&self.weak);
            let weak = self.weak.clone();
            self.session(|s| s.rates_timer.every(RATES_EVERY, move || count_rates(&weak)));
        }
    }
}

// One reading of the primary link's counters, on the pool; the rates change when it's back.
fn count_rates(weak: &Weak<NetworkManager>) {
    let Some(nm) = weak.upgrade() else { return };
    let device = {
        let s = nm.snapshot.borrow();
        s.links.iter().find(|l| Some(&l.id) == s.primary.as_ref()).and_then(|l| l.device.clone())
    };
    let Some(device) = device else {
        nm.rates.borrow_mut().reset();
        return set_rates(&nm, None);
    };
    // A reading still out is let be: abandoning it each tick would starve a slow one.
    if nm.session(|s| s.rates_read.borrow().is_some()) != Some(false) {
        return;
    }
    let weak = weak.clone();
    let read = Task::spawn(|_| async move {
        let counters = rates::read(device.clone()).await;
        let Some(nm) = weak.upgrade() else { return };
        // Done: let go of the task, which is this one.
        let this = nm.session(|s| s.rates_read.take()).flatten();
        this.into_iter().for_each(Task::detach);
        let next = counters.and_then(|c| nm.rates.borrow_mut().next(&device, c));
        if counters.is_none() || next.is_some() {
            set_rates(&nm, next);
        }
    });
    nm.session(|s| s.rates_read.replace(Some(read)));
}

fn set_rates(nm: &NetworkManager, rates: Option<(f64, f64)>) {
    {
        let mut s = nm.snapshot.borrow_mut();
        if rates.is_none() && s.rx_rate.is_none() && s.tx_rate.is_none() {
            return;
        }
        (s.rx_rate, s.tx_rate) = (rates.map(|r| r.0), rates.map(|r| r.1));
    }
    nm.notifier.notify();
}
