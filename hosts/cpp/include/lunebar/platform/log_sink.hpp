#pragma once

namespace lunebar::platform {

/// Sends `core` log lines to GLib's structured logging, so they reach the journal (or stderr)
/// like every other GLib message. The target becomes `GLIB_DOMAIN`. What is shown is
/// `core`'s log level (`--log-level`), not `G_MESSAGES_DEBUG`.
void install_glib_log_sink() noexcept;

} // namespace lunebar::platform
