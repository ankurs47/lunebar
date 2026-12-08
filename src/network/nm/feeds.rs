// The networks feed, a scan now and every 10 s, and the rates feed, the primary link's counters
// each second, each running while followed.
use std::cell::RefCell;
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::glib;

use super::NetworkManager;
use super::requests;
use crate::network::rates;

const SCAN_EVERY: Duration = Duration::from_secs(10);
const RATES_EVERY: Duration = Duration::from_secs(1);

impl NetworkManager {
    // A scan now and every 10 s while the networks feed runs.
    pub(super) fn follow_networks(&self, on: bool) {
        stop_timer(&self.scan_timer);
        // The first scan goes once the Wi-Fi devices are followed (refresh), which may be later.
        self.first_scan.set(on);
        self.scan_if_due();
        if on {
            let weak = self.weak.clone();
            self.scan_timer
                .replace(Some(every(SCAN_EVERY, move || requests::request_scans(&weak))));
        }
    }

    pub(super) fn scan_if_due(&self) {
        if self.first_scan.get() && !self.kinds.wireless.paths().is_empty() {
            self.first_scan.set(false);
            requests::request_scans(&self.weak);
        }
    }

    // A reading now, for a baseline, and each second while the rates feed runs; stopped, the
    // counting starts over, so a reopened dropdown doesn't average over the time it was closed.
    pub(super) fn follow_rates(&self, on: bool) {
        stop_timer(&self.rates_timer);
        self.rates.borrow_mut().reset();
        if on {
            count_rates(&self.weak);
            let weak = self.weak.clone();
            self.rates_timer.replace(Some(every(RATES_EVERY, move || count_rates(&weak))));
        }
    }
}

fn every(period: Duration, f: impl Fn() + 'static) -> glib::SourceId {
    glib::timeout_add_local(period, move || {
        f();
        glib::ControlFlow::Continue
    })
}

pub(super) fn stop_timer(timer: &RefCell<Option<glib::SourceId>>) {
    if let Some(source) = timer.borrow_mut().take() {
        source.remove();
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
    let (weak, generation) = (weak.clone(), nm.generation.get());
    glib::spawn_future_local(async move {
        let counters = rates::read(device.clone()).await;
        let current =
            |n: &Rc<NetworkManager>| n.generation.get() == generation && n.follow.get().rates;
        let Some(nm) = weak.upgrade().filter(current) else { return };
        let next = counters.and_then(|c| nm.rates.borrow_mut().next(&device, c));
        if counters.is_none() || next.is_some() {
            set_rates(&nm, next);
        }
    });
}

fn set_rates(nm: &NetworkManager, rates: Option<(f64, f64)>) {
    let (rx, tx) = rates.unwrap_or((f64::NAN, f64::NAN));
    {
        let mut s = nm.snapshot.borrow_mut();
        if rates.is_none() && s.rx_rate.is_nan() && s.tx_rate.is_nan() {
            return;
        }
        (s.rx_rate, s.tx_rate) = (rx, tx);
    }
    nm.notifier.notify();
}
