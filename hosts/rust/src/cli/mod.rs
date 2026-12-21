// Command-line parsing and subcommand dispatch (ipc.md, "Commands").
pub mod args;
mod commands;
pub mod headless;
pub(crate) mod init;

pub use commands::run;

/// Records the user's original `GTK_THEME` before `main` strips it from the process environment.
pub fn set_user_gtk_theme(theme: String) {
    let _ = crate::platform::env::USER_GTK_THEME.set(theme);
}
