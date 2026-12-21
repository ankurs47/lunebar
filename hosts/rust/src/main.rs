// The command line entry point (ipc.md, "Commands"): strips `GTK_THEME` before any thread starts,
// then hands off to `lunebar::cli::run`.
use std::process::ExitCode;

fn main() -> ExitCode {
    take_gtk_theme();
    lunebar::cli::run()
}

// Takes `GTK_THEME`, which overrides the theme Lunebar pins (theming.md), out of the bar's own
// environment, keeping it for the processes the bar starts.
#[expect(unsafe_code, reason = "changing the environment; see SAFETY")]
fn take_gtk_theme() {
    if let Ok(theme) = std::env::var("GTK_THEME") {
        lunebar::cli::set_user_gtk_theme(theme);
        // SAFETY: the first thing `main` does, before any thread exists that could read the
        // environment.
        unsafe { std::env::remove_var("GTK_THEME") };
    }
}
