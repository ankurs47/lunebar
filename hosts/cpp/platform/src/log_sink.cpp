#include "lunebar/platform/log_sink.hpp"

#include "lunebar/core/log.hpp"

#include <glib.h>

#include <cstdio>
#include <string>
#include <utility>

namespace lunebar::platform {

namespace {

GLogLevelFlags glib_level(core::LogLevel level) noexcept {
    switch (level) {
    // Never G_LOG_LEVEL_DEBUG: GLib hides it without `G_MESSAGES_DEBUG`, and `--log-level` has
    // already chosen what is shown.
    case core::LogLevel::Debug:
    case core::LogLevel::Info:
        return G_LOG_LEVEL_MESSAGE;
    case core::LogLevel::Warn:
        return G_LOG_LEVEL_WARNING;
    case core::LogLevel::Error:
    case core::LogLevel::Off:
        // Never G_LOG_LEVEL_ERROR: GLib aborts the process on it.
        return G_LOG_LEVEL_CRITICAL;
    }
    std::unreachable();
}

void glib_sink(core::LogLevel level, std::string_view target, std::string_view message) noexcept {
    try {
        // string_views are not NUL-terminated: copy both for GLib's `-1` (NUL-terminated) fields.
        const std::string domain(target);
        const std::string text(message);
        const GLogField fields[] = {
            {"GLIB_DOMAIN", domain.c_str(), -1},
            {"MESSAGE", text.c_str(), -1},
        };
        g_log_structured_array(glib_level(level), fields, std::size(fields));
    } catch (...) {
        std::fputs("[ERROR] log sink failed\n", stderr); // out of memory: as the stderr sink does
    }
}

} // namespace

void install_glib_log_sink() noexcept {
    core::set_log_sink(&glib_sink);
}

} // namespace lunebar::platform
