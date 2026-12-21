// Process environment saved at startup before GTK or worker threads initialize.
use std::sync::OnceLock;

/// `GTK_THEME` from the environment the bar started with, stripped before GTK initializes so the
/// bar keeps its own theme while child processes still inherit the user's (theming.md).
pub static USER_GTK_THEME: OnceLock<String> = OnceLock::new();
