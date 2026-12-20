// Keeps tests off the user's live display: `tools/bench/run.sh` sets `LUNEBAR_HEADLESS`.

/// Exits unless any display in the environment is the one `tools/bench/run.sh` started.
pub fn require() {
    let display = ["WAYLAND_DISPLAY", "DISPLAY"].iter().any(|v| std::env::var_os(v).is_some());
    if display && std::env::var_os("LUNEBAR_HEADLESS").is_none() {
        eprintln!("refusing to test on a live display: run it as `tools/bench/run.sh <command>`");
        std::process::exit(2);
    }
}
