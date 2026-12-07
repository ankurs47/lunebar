// The command line (ipc.md, "Commands"): runs the bar, checks a config, or sends `lunebar msg`.
// `init` and `secret` come with #59 and #94.
use std::cell::Cell;
use std::path::{Path, PathBuf};
use std::process::ExitCode;
use std::rc::Rc;

use gtk::glib;
use lunebar::app::Settings;
use lunebar::bridge::{Bridge, Options};
use lunebar::cli::{self, Command};
use lunebar::compositor::Compositor;
use lunebar::host::streams::USER_GTK_THEME;
use lunebar::ipc::{Paths, Request, client};
use lunebar::log::Filter;
use lunebar::services::Services;

const USAGE: u8 = 2;
const NO_BAR: u8 = 3;

fn main() -> ExitCode {
    take_gtk_theme();
    let args: Vec<String> = std::env::args().skip(1).collect();
    let command = match cli::parse(&args) {
        Ok(command) => command,
        Err(e) => {
            eprintln!("lunebar: {e}");
            return ExitCode::from(USAGE);
        }
    };
    match command {
        Command::Version => println!("lunebar {}", env!("CARGO_PKG_VERSION")),
        Command::Help => println!("{}", cli::help()),
        Command::Msg { request, json } => return send(&request, json),
        Command::Run { config, replace, log_level } => return run(config, replace, log_level),
        Command::Check { dir } => {
            install_default_log();
            return exit_code(run_check(&dir.unwrap_or_else(default_config_dir)));
        }
        Command::Test { file } => {
            install_default_log();
            return exit_code(run_test(&file));
        }
    }
    ExitCode::SUCCESS
}

fn default_config_dir() -> PathBuf {
    glib::user_config_dir().join("lunebar")
}

fn env_var(name: &str) -> Option<String> {
    std::env::var(name).ok()
}

fn install_default_log() {
    let messages_debug = env_var("G_MESSAGES_DEBUG");
    lunebar::log::install(Filter::new(log::Level::Info, messages_debug.as_deref()));
}

// `--log-level` over the default, `info`; a config's `log_level` comes with #28.
fn install_log(spec: Option<&str>) -> Result<String, String> {
    let spec = spec.unwrap_or("info");
    let filter = Filter::from_spec(spec, env_var("G_MESSAGES_DEBUG").as_deref())?;
    lunebar::log::install(filter);
    Ok(spec.to_owned())
}

fn run(config: Option<PathBuf>, replace: bool, log_level: Option<String>) -> ExitCode {
    let paths = match Paths::resolve(env_var) {
        Ok(paths) => paths,
        Err(e) => {
            eprintln!("lunebar: {e}");
            return ExitCode::from(1);
        }
    };
    set_socket_env(&paths.socket);
    let log_level = match install_log(log_level.as_deref()) {
        Ok(spec) => spec,
        Err(e) => {
            eprintln!("lunebar: --log-level: {e}");
            return ExitCode::from(USAGE);
        }
    };
    let config_dir = absolute(&config.unwrap_or_else(default_config_dir));
    lunebar::app::run(Settings { config_dir, paths, replace, log_level })
}

// `dir` resolved, or made absolute when it doesn't exist (yet): module names and the paths the JS
// layer checks are absolute.
fn absolute(dir: &Path) -> PathBuf {
    std::fs::canonicalize(dir)
        .or_else(|_| std::path::absolute(dir))
        .unwrap_or_else(|_| dir.to_owned())
}

// `lunebar msg`: 0 on success, 1 when the bar reports an error, 3 when no bar is running.
fn send(request: &Request, json: bool) -> ExitCode {
    let paths = match Paths::resolve(env_var) {
        Ok(paths) => paths,
        Err(e) => {
            eprintln!("lunebar: no bar to talk to: {e}");
            return ExitCode::from(NO_BAR);
        }
    };
    match client::send(&paths.socket, request) {
        Ok(Ok(result)) => {
            let text = if json { result.to_string() } else { client::text(request, &result) };
            if !text.is_empty() {
                println!("{text}");
            }
            ExitCode::SUCCESS
        }
        Ok(Err(e)) => {
            eprintln!("lunebar: {e}");
            ExitCode::from(1)
        }
        Err(client::Failure::NoBar(e)) => {
            eprintln!("lunebar: {e}");
            ExitCode::from(NO_BAR)
        }
        Err(client::Failure::Broken(e)) => {
            eprintln!("lunebar: {e}");
            ExitCode::from(1)
        }
    }
}

// Points the processes the bar starts at its socket (ipc.md, "Socket and protocol").
#[expect(unsafe_code, reason = "changing the environment; see SAFETY")]
fn set_socket_env(socket: &Path) {
    // SAFETY: called from `main` before GTK, the log or anything else that starts a thread.
    unsafe { std::env::set_var("LUNEBAR_SOCKET", socket) };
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
    let config_dir = file.parent().map_or_else(|| PathBuf::from("."), Path::to_owned);
    run_module(config_dir, Some(file), "lunebar:/lunebar/test_main.js")
}

// Loads the config in `dir` without showing bars or starting GTK (config.md, "Validation and
// lunebar check"); 0 when it loads.
fn run_check(dir: &Path) -> i32 {
    run_module(absolute(dir), None, "lunebar:/lunebar/check_main.js")
}

// Runs `entry` in a runtime with no bars until it calls `host.exit`; its status, or 1 if it
// couldn't load.
fn run_module(config_dir: PathBuf, test_file: Option<PathBuf>, entry: &str) -> i32 {
    let main_loop = glib::MainLoop::new(None, false);
    let status = Rc::new(Cell::new(None));
    let (quit, set) = (main_loop.clone(), status.clone());
    let options = Options {
        config_dir,
        test_file,
        // The first status counts: a module that skips (77) and then stops by throwing stays skipped.
        on_exit: Box::new(move |code| {
            if set.get().is_none() {
                set.set(Some(code));
            }
            quit.quit();
        }),
        register: None,
        // No compositor is started, so no capability holds until a test fakes one
        // (bridge/testing.rs).
        services: Services::new(Compositor::new("generic", |_| None)),
    };
    let bridge = match Bridge::start(options) {
        Ok(bridge) => bridge,
        Err(e) => {
            log::error!("can't start the JS runtime: {e}");
            return 1;
        }
    };
    if let Err(e) = bridge.import(entry) {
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
