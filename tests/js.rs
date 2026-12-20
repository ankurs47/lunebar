// The JS test modules in tests/js/, each run by the real binary's hidden `--test` entry, so they
// exercise the embedded JS layer as shipped. Widget tests skip (exit 77) without a display; run them
// in headless Sway: `tools/bench/run.sh cargo test --test js`.
use std::fs::File;
use std::io::{Read, Seek};
use std::path::Path;
use std::process::{Command, ExitStatus};
use std::time::Duration;

use wait_timeout::ChildExt;

const SKIPPED: i32 = 77;
/// What the bridge logs for a promise job that threw (`Uncaught::Job`).
const UNCAUGHT_JOB: &str = "a promise job threw";
/// Far above the slowest test, so only a hang reaches it: it then fails with its log, not blocks
/// CI (#319).
const DEADLINE: Duration = Duration::from_secs(60);

fn run(name: &str) {
    run_with(name, &[]);
}

fn run_with(name: &str, env: &[(&str, &str)]) {
    let file = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/js").join(format!("{name}.js"));
    let mut command = Command::new(env!("CARGO_BIN_EXE_lunebar"));
    command.arg("--test").arg(&file).envs(env.iter().copied());
    let (status, log) = run_until_deadline(command);
    let Some(status) = status else {
        panic!("{name} still running after {DEADLINE:?}, killed:\n{log}");
    };
    let code = status.code().unwrap_or(-1);
    if code == SKIPPED {
        eprintln!("{name}: skipped (no display)");
        return;
    }
    assert_eq!(code, 0, "{name} failed:\n{log}");
    // A throw in a promise job is logged, not raised, so a test passes over it.
    assert!(!log.contains(UNCAUGHT_JOB), "{name} logged an uncaught promise job:\n{log}");
}

/// Runs `command` with its stdout and stderr in one file, killing it at the deadline: its status
/// (`None` if killed) and what it printed. A file, not a pipe, so nothing needs reading meanwhile.
fn run_until_deadline(mut command: Command) -> (Option<ExitStatus>, String) {
    let mut log = tempfile::tempfile().expect("a temporary file");
    let out = log.try_clone().expect("the file clones");
    command.stdout(out.try_clone().expect("the file clones")).stderr(out);
    let mut child = command.spawn().expect("the binary runs");
    let status = child.wait_timeout(DEADLINE).expect("waiting for the test works");
    if status.is_none() {
        let _ = child.kill();
        let _ = child.wait();
    }
    (status, read_all(&mut log))
}

fn read_all(file: &mut File) -> String {
    let mut bytes = Vec::new();
    file.rewind().expect("the file rewinds");
    file.read_to_end(&mut bytes).expect("the log reads");
    String::from_utf8_lossy(&bytes).into_owned()
}

macro_rules! js_tests {
    ($($name:ident),* $(,)?) => {
        $(
            #[test]
            fn $name() {
                run(stringify!($name));
            }
        )*
        /// The modules run by the list, for `every_module_runs`.
        const LISTED: &[&str] = &[$(stringify!($name)),*];
    };
}

/// The modules with a test of their own below, and the helpers the tests import.
const RUN_BELOW: &[&str] = &["screenshot_example", "dbus_unreachable", "env"];
const HELPERS: &[&str] = &["harness", "tree"];

/// A module in tests/js/ that nothing here runs would never run in CI: each is listed, run below,
/// or a helper.
#[test]
fn every_module_runs() {
    let folder = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/js");
    let mut unrun: Vec<String> = std::fs::read_dir(&folder)
        .expect("tests/js reads")
        .filter_map(|entry| {
            let path = entry.expect("an entry reads").path();
            let name = path.file_stem()?.to_str()?.to_owned();
            (path.extension()? == "js").then_some(name)
        })
        .filter(|name| {
            ![LISTED, RUN_BELOW, HELPERS].iter().any(|known| known.contains(&name.as_str()))
        })
        .collect();
    unrun.sort();
    assert!(unrun.is_empty(), "tests/js modules nothing runs; add them to js_tests!: {unrun:?}");
}

js_tests!(
    locale,
    signals,
    async_derives,
    actions,
    helpers,
    console,
    tasks,
    errors,
    checks,
    sources,
    owner,
    concurrent,
    arming,
    blueprints,
    pick,
    bars,
    polls,
    watch,
    streams,
    http,
    ws,
    dbus,
    secrets,
    commands,
    widgets,
    bar_content,
    caps,
    compositor,
    audio,
    volume,
    builtins,
    calendar,
    dropdowns,
    dropdown_widgets,
    entry_widgets,
    primitives,
    icons,
    icon_widgets,
    window_builtins,
    power,
    media,
    media_widgets,
    power_widgets,
    behaviours,
    behaviour_widgets,
    network,
    network_widgets,
    bluetooth,
    bluetooth_widgets,
    wifi_password,
    quick_settings,
    brightness,
    brightness_widgets,
    location,
    tone,
    notify_errors,
    tray,
    tray_widgets,
    pending,
    pending_widgets,
    status_widgets,
    service_values,
    ipc,
    arguments,
    lost_owner,
    load_styles,
    docs_examples,
    defines,
    parts,
    weather,
    weather_widgets,
    notifications,
    notification_widgets,
    notification_daemons,
    system,
    system_widgets,
    sensors,
    stocks_example,
    gallery_example,
    custom_services,
    demand_feed,
    service_example
);

/// The screenshot example over fake grim, slurp, swaymsg and wl-copy, found first on the path;
/// they note what they were given in `LUNEBAR_FAKES`. Skips without a display.
#[test]
fn screenshot_example() {
    let root = Path::new(env!("CARGO_MANIFEST_DIR"));
    let fakes = root.join("tests/js/fixtures/screenshot");
    let notes = std::env::temp_dir().join(format!("lunebar-screenshot-{}", std::process::id()));
    std::fs::create_dir_all(&notes).expect("a temporary folder");
    let path = format!("{}:{}", fakes.display(), std::env::var("PATH").unwrap_or_default());
    let notes_text = notes.display().to_string();
    run_with("screenshot_example", &[("PATH", path.as_str()), ("LUNEBAR_FAKES", &notes_text)]);
    std::fs::remove_dir_all(&notes).expect("the temporary folder goes");
}

#[test]
fn dbus_unreachable() {
    let nowhere = "unix:path=/nonexistent/lunebar-test-bus";
    let env = [("DBUS_SYSTEM_BUS_ADDRESS", nowhere), ("DBUS_SESSION_BUS_ADDRESS", nowhere)];
    run_with("dbus_unreachable", &env);
}

#[test]
fn env() {
    run_with("env", &[("GTK_THEME", "Adwaita:dark")]);
}
