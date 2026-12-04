// Spike: Rust + gtk4-rs + QuickJS-ng (rquickjs) as a replacement for Vala + GJS. See README.md.
//
//   lunebar-spike            the bar (js/main.js)
//   lunebar-spike --test     js/tests.js, exit status = failures
//   lunebar-spike --reload N build and tear down the runtime N times, then report time and PSS
mod bridge;
mod engine;
mod work;

use std::cell::{Cell, RefCell};
use std::rc::Rc;

use gtk::prelude::*;
use gtk::{gdk, gio, glib};
use gtk4_layer_shell::{Edge, LayerShell};

use bridge::Bridge;
use engine::Engine;

#[derive(Clone, Copy)]
enum Mode {
    Bar,
    Test,
    Reload(u32),
}

// The engine and its bridge, torn down in that order: handles first, then the runtime.
struct Session {
    bridge: Rc<Bridge>,
    _engine: Engine,
}

impl Drop for Session {
    fn drop(&mut self) {
        self.bridge.shutdown();
    }
}

fn main() -> glib::ExitCode {
    let mode = parse_mode();
    let app = gtk::Application::builder()
        .application_id("dev.lunebar.spike")
        .flags(gio::ApplicationFlags::NON_UNIQUE)
        .build();
    let status = Rc::new(Cell::new(0));
    let session: Rc<RefCell<Option<Session>>> = Rc::default();
    let (s, st) = (session.clone(), status.clone());
    app.connect_activate(move |app| activate(app, mode, &s, &st));
    app.connect_shutdown(move |_| drop(session.borrow_mut().take()));
    app.run_with_args::<&str>(&[]);
    glib::ExitCode::from(status.get() as u8)
}

fn parse_mode() -> Mode {
    let args: Vec<String> = std::env::args().collect();
    match args.get(1).map(String::as_str) {
        Some("--test") => Mode::Test,
        Some("--reload") => Mode::Reload(args.get(2).and_then(|n| n.parse().ok()).unwrap_or(50)),
        _ => Mode::Bar,
    }
}

fn activate(
    app: &gtk::Application,
    mode: Mode,
    session: &Rc<RefCell<Option<Session>>>,
    status: &Rc<Cell<i32>>,
) {
    let bars = build_bars(app);
    let quit = quitter(app, status);
    match mode {
        Mode::Bar => *session.borrow_mut() = Some(start(bars, quit, "main.js", false)),
        Mode::Test => *session.borrow_mut() = Some(start(bars, quit, "tests.js", true)),
        Mode::Reload(n) => {
            reload_bench(&bars, n);
            quit(0);
        }
    }
}

fn start(bars: Vec<gtk::Box>, quit: Box<dyn Fn(i32)>, module: &str, hook: bool) -> Session {
    let engine = Engine::new(hook).expect("creating the QuickJS runtime");
    let bridge = Bridge::new(engine.context.clone(), bars, quit);
    bridge.enter(|ctx| engine::import(ctx, module));
    Session { bridge, _engine: engine }
}

fn quitter(app: &gtk::Application, status: &Rc<Cell<i32>>) -> Box<dyn Fn(i32)> {
    let (app, status) = (app.downgrade(), status.clone());
    Box::new(move |code| {
        status.set(code);
        if let Some(app) = app.upgrade() {
            app.quit();
        }
    })
}

// Builds a fresh runtime with main.js on the same bars `n` times, timing each and tracking PSS.
fn reload_bench(bars: &[gtk::Box], n: u32) {
    let pss_before = work::pss_kb();
    let mut times = Vec::new();
    for _ in 0..n {
        let started = std::time::Instant::now();
        drop(start(bars.to_vec(), Box::new(|_| {}), "main.js", false));
        times.push(started.elapsed().as_secs_f64() * 1000.0);
    }
    times.sort_by(f64::total_cmp);
    let median = times[times.len() / 2];
    let pss_after = work::pss_kb();
    println!("reload x{n}: median {median:.2} ms, PSS {pss_before} -> {pss_after} kB");
}

// A 32 px layer-shell bar along the top of each monitor, with a horizontal box for widgets.
fn build_bars(app: &gtk::Application) -> Vec<gtk::Box> {
    let monitors = gdk::Display::default().expect("a display").monitors();
    let monitors = (0..monitors.n_items()).filter_map(|i| monitors.item(i));
    let monitors = monitors.filter_map(|m| m.downcast::<gdk::Monitor>().ok());
    monitors.map(|m| build_bar(app, &m)).collect()
}

fn build_bar(app: &gtk::Application, monitor: &gdk::Monitor) -> gtk::Box {
    let window = gtk::ApplicationWindow::new(app);
    window.init_layer_shell();
    window.set_namespace(Some("lunebar-spike"));
    window.set_monitor(Some(monitor));
    for edge in [Edge::Top, Edge::Left, Edge::Right] {
        window.set_anchor(edge, true);
    }
    window.auto_exclusive_zone_enable();
    window.set_default_size(-1, 32);
    let row = gtk::Box::new(gtk::Orientation::Horizontal, 12);
    window.set_child(Some(&row));
    window.present();
    row
}
