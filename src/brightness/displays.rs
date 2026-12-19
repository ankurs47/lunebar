// The real brightness backend. While followed, backlights are read from sysfs each second (sysfs
// writes by other programs raise no event a plain process can watch without udev), and DDC/CI
// monitors are found once with `ddcutil detect`, then read every 30 s, or every 2 s while `live`
// is held. A failed read looks for the monitors again, which notices one unplugged. Stopping keeps
// the last levels; what was in flight is abandoned.
use std::cell::{Cell, RefCell};
use std::future::Future;
use std::path::PathBuf;
use std::rc::{Rc, Weak};
use std::time::Duration;

use super::backlight::{self, Backlight};
use super::{Backend, Display, Follow, Kind, Snapshot, ddc, logind};
use crate::dbus::Bus;
use crate::guard::{Tasks, Timer};
use crate::source::{Source, State, Write};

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

impl Session {
    fn new() -> Self {
        Self {
            backlight_timer: Timer::default(),
            ddc_timer: Timer::default(),
            ddc_tasks: Tasks::default(),
        }
    }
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

/// What exists only while levels are followed: dropping it stops the polling and abandons the
/// detections and reads in flight.
struct Session {
    backlight_timer: Timer,
    ddc_timer: Timer,
    /// The DDC/CI detection and reads.
    ddc_tasks: Tasks,
}

pub struct Displays {
    bus: Bus,
    sys: PathBuf,
    backlights: RefCell<Vec<Backlight>>,
    monitors: RefCell<Vec<Monitor>>,
    follow: Cell<Follow>,
    ddc: Cell<bool>,
    detecting: Cell<bool>,
    active: RefCell<Option<Session>>,
    snapshot: State<Snapshot>,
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
            active: RefCell::default(),
            snapshot: State::default(),
            weak: weak.clone(),
        })
    }

    /// Runs `f` on the session, if followed.
    fn session<R>(&self, f: impl FnOnce(&Session) -> R) -> Option<R> {
        self.active.borrow().as_ref().map(f)
    }

    // What `follow` does: starts what the feed needs, and stops everything when it needs nothing.
    fn follow_now(&self, follow: Follow) {
        let before = self.follow.replace(follow);
        if !follow.levels {
            self.stop();
            return;
        }
        if !before.levels {
            self.active.replace(Some(Session::new()));
            self.start_backlights();
        }
        if !before.levels || before.live != follow.live {
            self.start_monitors(follow.live);
        }
    }

    fn start_backlights(&self) {
        self.read_backlights();
        let weak = self.weak.clone();
        self.session(move |s| {
            s.backlight_timer.every(BACKLIGHT_PERIOD, move || {
                if let Some(d) = weak.upgrade() {
                    d.read_backlights();
                }
            })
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
        self.session(move |s| {
            s.ddc_timer.every(period, move || {
                if let Some(d) = weak.upgrade() {
                    d.read_monitors();
                }
            })
        });
    }

    fn detect(&self) {
        self.detect_with(ddc::detect());
    }

    // Finds the monitors with `find`; a result that comes after the feed stopped, or DDC/CI was
    // turned off, is abandoned with the session's tasks.
    fn detect_with(&self, find: impl Future<Output = Result<Vec<ddc::Monitor>, String>> + 'static) {
        if self.detecting.replace(true) {
            return;
        }
        let weak = self.weak.clone();
        self.session(move |s| {
            s.ddc_tasks.spawn(|_| async move {
                let found = find.await;
                if let Some(d) = weak.upgrade() {
                    d.detecting.set(false);
                    d.detected(found);
                }
            })
        });
    }

    fn detected(&self, found: Result<Vec<ddc::Monitor>, String>) {
        let found = found.unwrap_or_else(|e| {
            log::info!(target: "brightness", "no DDC/CI monitors: {e}");
            Vec::new()
        });
        self.keep_known(found);
        self.publish();
        self.read_monitors();
    }

    // Replaces the monitors with `found`; one on a bus already known keeps its level and range
    // until it is read again, so a re-detection doesn't blank it.
    fn keep_known(&self, found: Vec<ddc::Monitor>) {
        let mut monitors = self.monitors.borrow_mut();
        let known = std::mem::take(&mut *monitors);
        let monitor = |found: ddc::Monitor| {
            let before = known.iter().find(|m| m.found.bus == found.bus);
            let (level, max, writes) =
                before.map_or((None, 100, 0), |m| (m.level, m.max, m.writes));
            Monitor { found, level, max, reading: false, writes }
        };
        *monitors = found.into_iter().map(monitor).collect();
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
        let weak = self.weak.clone();
        self.session(move |s| {
            s.ddc_tasks.spawn(move |_| async move {
                let read = ddc::read(bus).await;
                let Some(d) = weak.upgrade() else { return };
                d.with_monitor(bus, |m| {
                    m.reading = false;
                    Some(())
                });
                d.monitor_read(bus, writes, read);
            })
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
        // Outside the borrow: dropping the session stops its timers and abandons its tasks.
        let session = self.active.take();
        drop(session);
        self.forget_reads();
    }

    /// Stops the DDC/CI polling and drops what's in flight.
    fn stop_ddc(&self) {
        self.session(move |s| {
            s.ddc_timer.stop();
            s.ddc_tasks.abort_all();
        });
        self.forget_reads();
    }

    // Nothing is in flight any more: a detection or a read may start again.
    fn forget_reads(&self) {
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
        self.snapshot.set(snapshot);
    }

    fn set_backlight(&self, name: &str, level: u32) -> Write {
        let max = self.backlights.borrow().iter().find(|b| b.name == name).map(|b| b.max);
        let (weak, name, bus) = (self.weak.clone(), name.to_owned(), self.bus.clone());
        Box::pin(async move {
            let max = max.ok_or_else(|| format!("no backlight {name}"))?;
            let result = logind::set_brightness(&bus, &name, backlight::raw(level, max)).await;
            if let Some(d) = weak.upgrade() {
                d.read_backlights();
            }
            result.map_err(|e| format!("can't set backlight {name}: {e}"))
        })
    }

    fn set_monitor(&self, bus: u32, level: u32) -> Write {
        let sent = self.with_monitor(bus, |m| {
            m.writes += 1;
            Some((m.max, m.writes))
        });
        let weak = self.weak.clone();
        Box::pin(async move {
            let (max, writes) = sent.ok_or_else(|| format!("no DDC/CI monitor on bus {bus}"))?;
            let result = ddc::write(bus, backlight::raw(level, max)).await;
            if let (Ok(()), Some(d)) = (&result, weak.upgrade()) {
                d.monitor_written(bus, writes, level);
            }
            result.map_err(|e| format!("can't set DDC/CI bus {bus}: {e}"))
        })
    }

    // A write that a newer one has overtaken says nothing about where the level is going.
    fn monitor_written(&self, bus: u32, writes: u64, level: u32) {
        let held = self.with_monitor(bus, |m| {
            (m.writes == writes).then(|| {
                m.level = Some(level);
            })
        });
        if held.is_some() {
            self.publish();
        }
    }
}

fn refused(id: &str) -> Write {
    let reason = format!("no display {id}");
    Box::pin(std::future::ready(Err(reason)))
}

impl Source for Displays {
    type Snapshot = Snapshot;
    type Follow = Follow;

    fn listen(&self, on_change: Rc<dyn Fn()>) {
        self.snapshot.listen(on_change);
    }

    fn follow(&self, follow: Follow) {
        self.snapshot.deferring(|| self.follow_now(follow));
    }

    fn snapshot(&self) -> Snapshot {
        self.snapshot.get()
    }
}

impl Backend for Displays {
    fn set_level(&self, id: &str, level: u32) -> Write {
        match id.split_once(':') {
            Some(("backlight", name)) => self.set_backlight(name, level),
            Some(("ddc", bus)) => match bus.parse() {
                Ok(bus) => self.set_monitor(bus, level),
                Err(_) => refused(id),
            },
            _ => refused(id),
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
            assert!(displays.active.borrow().is_none(), "the timers went with the session");
            assert_eq!(levels(&displays), vec![Some(70)], "stopped keeps the levels");
        });
    }

    fn followed_without_ddc() -> Rc<Displays> {
        let displays = Displays::under(Bus::System, temp_dir().path().into());
        displays.use_ddc(false);
        displays.follow(Follow { levels: true, live: false });
        displays
    }

    fn lg(bus: u32) -> ddc::Monitor {
        ddc::Monitor { bus, model: "LG HDR 4K".into(), output: None }
    }

    #[test]
    fn a_detection_finishing_after_ddc_is_turned_off_is_dropped() {
        on_main_context(|| {
            let displays = followed_without_ddc();
            let (finish, found) = futures_channel::oneshot::channel();
            let held = Rc::new(());
            let alive = Rc::downgrade(&held);
            displays.detect_with(async move {
                let _held = held;
                finish_of(found).await
            });
            assert!(displays.detecting.get());
            displays.use_ddc(true);
            displays.use_ddc(false);
            assert!(!displays.detecting.get(), "a detection may start once it's back on");
            assert!(alive.upgrade().is_none(), "the abandoned detection is freed");
            let _ = finish.send(Ok(vec![lg(6)]));
            crate::testing::turn();
            assert!(displays.monitors.borrow().is_empty());
            assert!(displays.snapshot().displays.is_empty());
        });
    }

    async fn finish_of(
        found: futures_channel::oneshot::Receiver<Result<Vec<ddc::Monitor>, String>>,
    ) -> Result<Vec<ddc::Monitor>, String> {
        found.await.unwrap_or_else(|_| Err("dropped".into()))
    }

    #[test]
    fn a_detection_that_finishes_publishes_the_monitors() {
        on_main_context(|| {
            let displays = followed_without_ddc();
            displays.detect_with(std::future::ready(Ok(vec![lg(6)])));
            assert!(run_until(|| displays.snapshot().displays.len() == 1));
            assert!(!displays.detecting.get());
        });
    }

    #[test]
    fn detecting_again_keeps_the_level_and_range_of_a_known_bus() {
        on_main_context(|| {
            let displays = Displays::under(Bus::System, temp_dir().path().into());
            displays.keep_known(vec![lg(6)]);
            displays.with_monitor(6, |m| {
                (m.level, m.max) = (Some(40), 200);
                Some(())
            });
            displays.keep_known(vec![lg(6), lg(7)]);
            let known = |bus| displays.with_monitor(bus, |m| Some((m.level, m.max)));
            assert_eq!(known(6), Some((Some(40), 200)));
            assert_eq!(known(7), Some((None, 100)), "a new bus starts blank");
        });
    }

    #[test]
    fn a_write_overtaken_by_a_newer_one_leaves_the_level_alone() {
        on_main_context(|| {
            let displays = Displays::under(Bus::System, temp_dir().path().into());
            displays.keep_known(vec![lg(6)]);
            let level = || displays.with_monitor(6, |m| Some(m.level)).flatten();
            displays.with_monitor(6, |m| {
                m.writes = 2;
                Some(())
            });
            displays.monitor_written(6, 1, 30);
            assert_eq!(level(), None, "the first write was overtaken by the second");
            displays.monitor_written(6, 2, 60);
            assert_eq!(level(), Some(60));
        });
    }

    #[test]
    fn a_write_to_an_unknown_display_is_refused() {
        on_main_context(|| {
            use futures_util::FutureExt;
            let displays = Displays::under(Bus::System, temp_dir().path().into());
            for id in ["backlight:none", "ddc:x", "ddc:4", "other"] {
                let result = displays.set_level(id, 50).now_or_never();
                assert!(matches!(result, Some(Err(_))), "{id} is refused");
            }
        });
    }
}
