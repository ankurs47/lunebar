// Keeps tests off the user's live display: `tools/bench/run.sh` sets `LUNEBAR_HEADLESS`.

/// Panics unless any display in the environment is the one `tools/bench/run.sh` started.
pub fn require() {
    let display = ["WAYLAND_DISPLAY", "DISPLAY"].iter().any(|v| std::env::var_os(v).is_some());
    let headless = std::env::var_os("LUNEBAR_HEADLESS").is_some();
    assert!(
        !is_live(display, headless),
        "refusing to test on a live display: run it as `tools/bench/run.sh <command>`"
    );
}

fn is_live(display: bool, headless: bool) -> bool {
    display && !headless
}

#[cfg(test)]
mod tests {
    use super::is_live;

    #[test]
    fn only_a_display_not_made_by_run_sh_is_live() {
        assert!(is_live(true, false));
        assert!(!is_live(true, true));
        assert!(!is_live(false, false));
    }
}
