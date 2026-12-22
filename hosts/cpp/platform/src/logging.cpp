#include "lunebar/platform/logging.hpp"

#include <glib.h>

#include <spdlog/spdlog.h>

#include <csignal>
#include <execinfo.h>
#include <format>
#include <mutex>
#include <string>
#include <unistd.h>

namespace lunebar::platform {

namespace {

GLogLevelFlags to_glib_level(spdlog::level::level_enum lvl) noexcept {
    switch (lvl) {
    case spdlog::level::trace:
    case spdlog::level::debug:
        return G_LOG_LEVEL_DEBUG;
    case spdlog::level::info:
        return G_LOG_LEVEL_INFO;
    case spdlog::level::warn:
        return G_LOG_LEVEL_WARNING;
    case spdlog::level::err:
    case spdlog::level::critical:
        // Never emit G_LOG_LEVEL_ERROR, which aborts the process in GLib.
        return G_LOG_LEVEL_CRITICAL;
    case spdlog::level::off:
    case spdlog::level::n_levels:
        return G_LOG_LEVEL_MESSAGE;
    }
    return G_LOG_LEVEL_MESSAGE;
}

std::mutex g_sink_mutex;
std::shared_ptr<GlibLogSink> g_sink;
spdlog::level::level_enum g_default_level = spdlog::level::info;

std::shared_ptr<GlibLogSink> shared_sink() {
    std::scoped_lock lock(g_sink_mutex);
    if (!g_sink) {
        g_sink = std::make_shared<GlibLogSink>();
        g_sink->set_pattern("%v");
    }
    return g_sink;
}

void write_literal(const char* text) noexcept {
    std::size_t len = 0;
    while (text[len] != '\0') {
        ++len;
    }
    const auto written = ::write(STDERR_FILENO, text, len);
    (void)written;
}

void crash_signal_handler(int sig) noexcept {
    write_literal("\nlunebar: fatal signal received, backtrace:\n");
    void* frames[64];
    const int count = ::backtrace(frames, 64);
    if (count > 0) {
        ::backtrace_symbols_fd(frames, count, STDERR_FILENO);
    }
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}

} // namespace

void GlibLogSink::sink_it_(const spdlog::details::log_msg& msg) {
    spdlog::memory_buf_t formatted;
    formatter_->format(msg, formatted);
    std::string text(formatted.data(), formatted.size());
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
        text.pop_back();
    }

    const std::string domain =
        msg.logger_name.empty()
            ? std::string("lunebar")
            : std::format("lunebar.{}",
                          std::string_view(msg.logger_name.data(), msg.logger_name.size()));
    g_log(domain.c_str(), to_glib_level(msg.level), "%s", text.c_str());
}

void init_logging(bool verbose) {
    {
        std::scoped_lock lock(g_sink_mutex);
        g_default_level = verbose ? spdlog::level::debug : spdlog::level::info;
    }
    auto sink = shared_sink();
    auto root = std::make_shared<spdlog::logger>("lunebar", sink);
    root->set_level(verbose ? spdlog::level::debug : spdlog::level::info);
    spdlog::set_default_logger(std::move(root));
}

std::shared_ptr<spdlog::logger> logger(std::string_view service) {
    std::string name(service);
    if (auto existing = spdlog::get(name)) {
        return existing;
    }
    auto created = std::make_shared<spdlog::logger>(name, shared_sink());
    {
        std::scoped_lock lock(g_sink_mutex);
        created->set_level(g_default_level);
    }
    spdlog::register_logger(created);
    return created;
}

void install_crash_handler() noexcept {
    for (int sig : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) {
        std::signal(sig, &crash_signal_handler);
    }
}

} // namespace lunebar::platform
