#pragma once

#include <spdlog/logger.h>
#include <spdlog/sinks/base_sink.h>

#include <memory>
#include <mutex>
#include <string_view>

namespace lunebar::platform {

/// `spdlog` sink forwarding formatted records to GLib's logging system (`g_log`) using the
/// logger's name as the GLib log domain (`lunebar.<service>`).
class GlibLogSink final : public spdlog::sinks::base_sink<std::mutex> {
protected:
    void sink_it_(const spdlog::details::log_msg& msg) override;
    void flush_() override {}
};

/// Configures spdlog with a GLib sink as the default logger.
void init_logging(bool verbose = false);

/// Returns a named per-service logger sharing the configured GLib sink.
[[nodiscard]] std::shared_ptr<spdlog::logger> logger(std::string_view service);

/// Installs fatal crash signal handlers that emit a backtrace to stderr before re-raising.
void install_crash_handler() noexcept;

} // namespace lunebar::platform
