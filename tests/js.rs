// The JS test modules in tests/js/, each run by the real binary's hidden `--test` entry, so they
// exercise the embedded JS layer as shipped. Widget tests skip (exit 77) without a display; run them
// in headless Sway: `tools/bench/run.sh cargo test --test js`.
use std::path::Path;
use std::process::Command;

const SKIPPED: i32 = 77;

fn run(name: &str) {
    run_with(name, &[]);
}

fn run_with(name: &str, env: &[(&str, &str)]) {
    let file = Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/js").join(format!("{name}.js"));
    let output = Command::new(env!("CARGO_BIN_EXE_lunebar"))
        .arg("--test")
        .arg(&file)
        .envs(env.iter().copied())
        .output()
        .expect("the binary runs");
    let code = output.status.code().unwrap_or(-1);
    if code == SKIPPED {
        eprintln!("{name}: skipped (no display)");
        return;
    }
    assert_eq!(
        code,
        0,
        "{name} failed:\n{}{}",
        String::from_utf8_lossy(&output.stdout),
        String::from_utf8_lossy(&output.stderr)
    );
}

macro_rules! js_tests {
    ($($name:ident),* $(,)?) => {
        $(
            #[test]
            fn $name() {
                run(stringify!($name));
            }
        )*
    };
}

js_tests!(
    signals,
    async_derives,
    actions,
    helpers,
    console,
    tasks,
    errors,
    checks,
    sources,
    abortable,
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
    tray,
    tray_widgets,
    pending,
    pending_widgets,
    status_widgets,
    service_values,
    ipc,
    arguments,
    lost_owner,
    defines,
    parts,
    weather,
    weather_widgets,
    notifications,
    notification_widgets,
    notification_daemons,
    stocks_example,
    gallery_example,
    custom_services,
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
