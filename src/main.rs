// The command line (ipc.md, "Commands"); `check`, `init` and `msg` come with #32.
use std::cell::Cell;
use std::path::{Path, PathBuf};
use std::process::ExitCode;
use std::rc::Rc;

use gtk::glib;
use lunebar::bridge::{Bridge, Options};
use lunebar::compositor::Compositor;
use lunebar::host::streams::USER_GTK_THEME;
use lunebar::log::Filter;
use lunebar::services::Services;

fn main() -> ExitCode {
    take_gtk_theme();
    let args: Vec<String> = std::env::args().collect();
    if args.iter().any(|a| a == "--version") {
        println!("lunebar {}", env!("CARGO_PKG_VERSION"));
        return ExitCode::SUCCESS;
    }
    // The level comes from --log-level and the config once they exist (#32, #28).
    let messages_debug = std::env::var("G_MESSAGES_DEBUG").ok();
    lunebar::log::install(Filter::new(log::Level::Info, messages_debug.as_deref()));
    match args.as_slice() {
        // Hidden: runs a JS test module (tests/js/) in the real binary, with no bars.
        [_, flag, file] if flag == "--test" => exit_code(run_test(Path::new(file))),
        [_] => lunebar::app::run(&glib::user_config_dir().join("lunebar")),
        _ => {
            eprintln!("usage: lunebar [--version]");
            ExitCode::from(2)
        }
    }
}

// Takes `GTK_THEME`, which overrides the theme Lunebar pins (theming.md), out of the bar's own
// environment, keeping it for the processes the bar starts.
#[expect(unsafe_code, reason = "changing the environment; see SAFETY")]
fn take_gtk_theme() {
    if let Ok(theme) = std::env::var("GTK_THEME") {
        let _ = USER_GTK_THEME.set(theme);
        // SAFETY: the first thing `main` does, before any thread exists that could read the
        // environment.
        unsafe { std::env::remove_var("GTK_THEME") };
    }
}

fn exit_code(status: i32) -> ExitCode {
    ExitCode::from(u8::try_from(status).unwrap_or(1))
}

// Runs the test module until it calls `host.exit`; its status, or 1 if it couldn't load. GTK
// starts only when there is a display, so widget tests can skip (77) without one.
fn run_test(file: &Path) -> i32 {
    let file = std::fs::canonicalize(file).unwrap_or_else(|_| file.to_owned());
    if std::env::var_os("WAYLAND_DISPLAY").is_some()
        && gtk::init().is_ok()
        && let Some(display) = gtk::gdk::Display::default()
    {
        lunebar::icons::register(&display);
    }
    let main_loop = glib::MainLoop::new(None, false);
    let status = Rc::new(Cell::new(None));
    let (quit, set) = (main_loop.clone(), status.clone());
    let options = Options {
        config_dir: file.parent().map_or_else(|| PathBuf::from("."), Path::to_owned),
        test_file: Some(file),
        // The first status counts: a module that skips (77) and then stops by throwing stays skipped.
        on_exit: Box::new(move |code| {
            if set.get().is_none() {
                set.set(Some(code));
            }
            quit.quit();
        }),
        register: None,
        // No compositor runs under `--test`: none is started, so no capability holds until a
        // test fakes one (bridge/testing.rs).
        services: Services::new(Compositor::new("generic", |_| None)),
    };
    let bridge = match Bridge::start(options) {
        Ok(bridge) => bridge,
        Err(e) => {
            log::error!("can't start the JS runtime: {e}");
            return 1;
        }
    };
    if let Err(e) = bridge.import("lunebar:/lunebar/test_main.js") {
        log::error!("{e}");
        return 1;
    }
    // A module that finished during the import has exited already; quitting a loop before it runs
    // does nothing.
    if status.get().is_none() {
        main_loop.run();
    }
    bridge.shutdown();
    status.get().unwrap_or(1)
}
