// The real brightness backend. While followed, backlights are read from sysfs each second (sysfs
// writes by other programs raise no event a plain process can watch without udev), and DDC/CI
// monitors are found once with `ddcutil detect`, then read every 30 s, or every 2 s while `live`
// is held. A failed read looks for the monitors again, which notices one unplugged. Stopping keeps
// the last levels; replies for an older start are dropped.
use std::cell::{Cell, RefCell};
use std::path::PathBuf;
use std::rc::{Rc, Weak};
use std::time::Duration;

use gtk::glib;

use super::backlight::{self, Backlight};
use super::{Backend, Display, Follow, Kind, Snapshot, ddc, logind};
use crate::dbus::Bus;
use crate::guard::Timer;
use crate::source::{Source, State};

const BACKLIGHT_PERIOD: Duration = Duration::from_secs(1);
const DDC_PERIOD: Duration = Duration::from_secs(30);
const DDC_LIVE_PERIOD: Duration = Duration::from_secs(2);

struct Monitor {
    found: ddc::Monitor,
    level: Option<u32>,
    max: u32,
    reading: bool,
    /// Writes sent so far: a read started before the latest write is stale.
    writes: u64,
}

impl Monitor {
    fn display(&self) -> Display {
        let name = Some(self.found.model.clone()).filter(|m| !m.is_empty());
        Display {
            id: format!("ddc:{}", self.found.bus),
            name: name.unwrap_or_else(|| "Monitor".into()),
            kind: Kind::Ddc,
            level: self.level,
            output: self.found.output.clone(),
        }
    }
}

pub struct Displays {
    bus: Bus,
    sys: PathBuf,
    backlights: RefCell<Vec<Backlight>>,
    monitors: RefCell<Vec<Monitor>>,
    follow: Cell<Follow>,
    ddc: Cell<bool>,
    detecting: Cell<bool>,
    /// Bumped on each stop: replies for an older start are dropped.
    generation: Cell<u64>,
    backlight_timer: Timer,
    ddc_timer: Timer,
    snapshot: State<Snapshot>,
    /// Inside `follow`, where a change is told from the main loop.
    in_follow: Cell<bool>,
    weak: Weak<Displays>,
}

impl Displays {
    pub fn new(bus: Bus) -> Rc<Self> {
        Self::under(bus, "/sys".into())
    }

    fn under(bus: Bus, sys: PathBuf) -> Rc<Self> {
        Rc::new_cyclic(|weak| Self {
            bus,
            sys,
            backlights: RefCell::default(),
            monitors: RefCell::default(),
            follow: Cell::default(),
            ddc: Cell::new(true),
            detecting: Cell::default(),
            generation: Cell::default(),
            backlight_timer: Timer::default(),
            ddc_timer: Timer::default(),
            snapshot: State::default(),
            in_follow: Cell::default(),
            weak: weak.clone(),
        })
    }

    fn start_backlights(&self) {
        self.read_backlights();
        let weak = self.weak.clone();
        self.backlight_timer.every(BACKLIGHT_PERIOD, move || {
            if let Some(d) = weak.upgrade() {
                d.read_backlights();
            }
        });
    }

    fn read_backlights(&self) {
        let read = backlight::read_all(&self.sys);
        if *self.backlights.borrow() != read {
            self.backlights.replace(read);
            self.publish();
        }
    }

    // Polls the monitors at the rate `live` asks for, finding them first when not yet found.
    fn start_monitors(&self, live: bool) {
        if !self.ddc.get() {
            return;
        }
        if self.monitors.borrow().is_empty() {
            self.detect();
        } else {
            self.read_monitors();
        }
        let weak = self.weak.clone();
        let period = if live { DDC_LIVE_PERIOD } else { DDC_PERIOD };
        self.ddc_timer.every(period, move || {
            if let Some(d) = weak.upgrade() {
                d.read_monitors();
            }
        });
    }

    fn detect(&self) {
        if self.detecting.replace(true) {
            return;
        }
        let (weak, generation) = (self.weak.clone(), self.generation.get());
        glib::spawn_future_local(async move {
            let found = ddc::detect().await;
            if let Some(d) = weak.upgrade() {
                d.detect_finished(generation, found);
            }
        });
    }

    /// A detection's result, dropped if the feed stopped or DDC/CI was turned off meanwhile; a
    /// later detection may be running then, so its flag is left alone too.
    fn detect_finished(&self, generation: u64, found: Result<Vec<ddc::Monitor>, String>) {
        if self.generation.get() == generation {
            self.detecting.set(false);
            self.detected(found);
        }
    }

    fn detected(&self, found: Result<Vec<ddc::Monitor>, String>) {
        let found = found.unwrap_or_else(|e| {
            log::info!(target: "brightness", "no DDC/CI monitors: {e}");
            Vec::new()
        });
        let monitor = |found| Monitor { found, level: None, max: 100, reading: false, writes: 0 };
        self.monitors.replace(found.into_iter().map(monitor).collect());
        self.publish();
        self.read_monitors();
    }

    fn read_monitors(&self) {
        let buses: Vec<u32> = self.monitors.borrow().iter().map(|m| m.found.bus).collect();
        for bus in buses {
            self.read_monitor(bus);
        }
    }

    fn read_monitor(&self, bus: u32) {
        let Some(writes) = self.with_monitor(bus, |m| {
            let idle = !std::mem::replace(&mut m.reading, true);
            idle.then_some(m.writes)
        }) else {
            return;
        };
        let (weak, generation) = (self.weak.clone(), self.generation.get());
        glib::spawn_future_local(async move {
            let read = ddc::read(bus).await;
            let Some(d) = weak.upgrade().filter(|d| d.generation.get() == generation) else {
                return;
            };
            d.with_monitor(bus, |m| {
                m.reading = false;
                Some(())
            });
            d.monitor_read(bus, writes, read);
        });
    }

    fn monitor_read(&self, bus: u32, writes: u64, read: Result<(u32, u32), String>) {
        match read {
            Ok((current, max)) => {
                self.with_monitor(bus, |m| {
                    (m.writes == writes).then(|| {
                        m.level = Some(backlight::percent(current, max));
                        m.max = max;
                    })
                });
                self.publish();
            }
            Err(e) => {
                log::info!(target: "brightness", "DDC/CI bus {bus}: {e}; looking again");
                self.detect();
            }
        }
    }

    fn with_monitor<T>(&self, bus: u32, f: impl FnOnce(&mut Monitor) -> Option<T>) -> Option<T> {
        self.monitors.borrow_mut().iter_mut().find(|m| m.found.bus == bus).and_then(f)
    }

    fn stop(&self) {
        self.backlight_timer.stop();
        self.stop_ddc();
    }

    /// Stops the DDC/CI polling and drops what's in flight: detections and reads finishing later
    /// see a newer generation.
    fn stop_ddc(&self) {
        self.generation.set(self.generation.get() + 1);
        self.ddc_timer.stop();
        self.detecting.set(false);
        for m in self.monitors.borrow_mut().iter_mut() {
            m.reading = false;
        }
    }

    fn publish(&self) {
        let backlights = self.backlights.borrow();
        let monitors = self.monitors.borrow();
        let displays = backlights.iter().map(Backlight::display);
        let displays = displays.chain(monitors.iter().map(Monitor::display)).collect();
        let snapshot = Snapshot { displays };
        match self.in_follow.get() {
            true => self.snapshot.set_later(snapshot),
            false => drop(self.snapshot.set(snapshot)),
        }
    }

    fn set_backlight(&self, name: &str, level: u32, done: Box<dyn FnOnce(bool)>) {
        let max = self.backlights.borrow().iter().find(|b| b.name == name).map(|b| b.max);
        let Some(max) = max else { return done(false) };
        let (weak, name, bus) = (self.weak.clone(), name.to_owned(), self.bus.clone());
        glib::spawn_future_local(async move {
            let result = logind::set_brightness(&bus, &name, backlight::raw(level, max)).await;
            if let Err(e) = &result {
                log::warn!(target: "brightness", "can't set backlight {name}: {e}");
            }
            if let Some(d) = weak.upgrade() {
                d.read_backlights();
            }
            done(result.is_ok());
        });
    }

    fn set_monitor(&self, bus: u32, level: u32, done: Box<dyn FnOnce(bool)>) {
        let max = self.with_monitor(bus, |m| {
            m.writes += 1;
            Some(m.max)
        });
        let Some(max) = max else { return done(false) };
        let weak = self.weak.clone();
        glib::spawn_future_local(async move {
            let result = ddc::write(bus, backlight::raw(level, max)).await;
            if let Some(d) = weak.upgrade() {
                d.monitor_written(bus, level, &result);
            }
            done(result.is_ok());
        });
    }

    fn monitor_written(&self, bus: u32, level: u32, result: &Result<(), String>) {
        match result {
            Ok(()) => {
                self.with_monitor(bus, |m| {
                    m.level = Some(level);
                    Some(())
                });
                self.publish();
            }
            Err(e) => log::warn!(target: "brightness", "can't set DDC/CI bus {bus}: {e}"),
        }
    }
}

impl Source for Displays {
    type Snapshot = Snapshot;
    type Follow = Follow;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.snapshot.listen(on_change);
    }

    fn follow(&self, follow: Follow) {
        self.in_follow.set(true);
        self.follow_now(follow);
        self.in_follow.set(false);
    }

    fn snapshot(&self) -> Snapshot {
        self.snapshot.get()
    }
}

impl Displays {
    fn follow_now(&self, follow: Follow) {
        let before = self.follow.replace(follow);
        if !follow.levels {
            self.stop();
            return;
        }
        if !before.levels {
            self.start_backlights();
        }
        if !before.levels || before.live != follow.live {
            self.start_monitors(follow.live);
        }
    }
}

impl Backend for Displays {
    fn set_level(&self, id: &str, level: u32, done: Box<dyn FnOnce(bool)>) {
        match id.split_once(':') {
            Some(("backlight", name)) => self.set_backlight(name, level, done),
            Some(("ddc", bus)) => match bus.parse() {
                Ok(bus) => self.set_monitor(bus, level, done),
                Err(_) => done(false),
            },
            _ => done(false),
        }
    }

    fn use_ddc(&self, on: bool) {
        if self.ddc.replace(on) == on {
            return;
        }
        if !on {
            self.stop_ddc();
            self.monitors.replace(Vec::new());
            self.publish();
        } else if self.follow.get().levels {
            self.start_monitors(self.follow.get().live);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::testing::{on_main_context, run_until, temp_dir};

    #[test]
    fn backlights_are_followed_and_published_without_ddc() {
        on_main_context(|| {
            let sys = temp_dir();
            let dir = sys.path().join("class/backlight/acpi_video0");
            std::fs::create_dir_all(&dir).expect("a folder");
            std::fs::write(dir.join("max_brightness"), "10").expect("a file");
            std::fs::write(dir.join("brightness"), "3").expect("a file");
            let displays = Displays::under(Bus::System, sys.path().into());
            displays.use_ddc(false);
            let notified = Rc::new(Cell::new(0));
            let count = notified.clone();
            displays.listen(Rc::new(move || count.set(count.get() + 1)));
            displays.follow(Follow { levels: true, live: false });
            let levels = |d: &Displays| d.snapshot().displays.iter().map(|d| d.level).collect();
            assert_eq!(levels(&displays), Vec::from([Some(30)]));
            assert_eq!(notified.get(), 0, "told from the main loop, not inside follow");
            assert!(run_until(|| notified.get() == 1));
            std::fs::write(dir.join("brightness"), "7").expect("a file");
            displays.read_backlights();
            displays.read_backlights();
            assert_eq!((levels(&displays), notified.get()), (vec![Some(70)], 2));
            displays.follow(Follow::default());
            assert!(!displays.backlight_timer.is_pending());
            assert_eq!(levels(&displays), vec![Some(70)], "stopped keeps the levels");
        });
    }

    #[test]
    fn a_detection_finishing_after_ddc_is_turned_off_is_dropped() {
        on_main_context(|| {
            let displays = Displays::under(Bus::System, temp_dir().path().into());
            let monitor = ddc::Monitor { bus: 6, model: "LG HDR 4K".into(), output: None };
            // A detection in flight when DDC/CI is turned off.
            let generation = displays.generation.get();
            displays.detecting.set(true);
            displays.use_ddc(false);
            assert!(!displays.detecting.get(), "a detection may start once it's back on");
            displays.detect_finished(generation, Ok(vec![monitor]));
            assert!(displays.monitors.borrow().is_empty());
            assert!(displays.snapshot().displays.is_empty());
        });
    }

    #[test]
    fn a_write_to_an_unknown_display_is_refused() {
        on_main_context(|| {
            let displays = Displays::under(Bus::System, temp_dir().path().into());
            let refused = Rc::new(Cell::new(0));
            for id in ["backlight:none", "ddc:x", "ddc:4", "other"] {
                let r = refused.clone();
                displays.set_level(id, 50, Box::new(move |ok| r.set(r.get() + u32::from(!ok))));
            }
            assert_eq!(refused.get(), 4);
        });
    }
}
