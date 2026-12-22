#pragma once

namespace lunebar::platform {

/// Sends `core` log lines to GLib's structured logging, so they reach the journal (or stderr)
/// like every other GLib message. The target becomes `GLIB_DOMAIN`. Debug lines are subject to
/// `G_MESSAGES_DEBUG`, as in any GLib program.
void install_glib_log_sink() noexcept;

} // namespace lunebar::platform
