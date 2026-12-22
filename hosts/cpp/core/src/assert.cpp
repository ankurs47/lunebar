#include "lunebar/core/assert.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <format>

#if defined(LUNEBAR_HAS_STD_STACKTRACE) && LUNEBAR_HAS_STD_STACKTRACE
#include <stacktrace>
#endif

namespace lunebar::core {

namespace {

void default_violation_handler(std::string_view kind, std::string_view expr,
                               std::string_view message, std::source_location loc) noexcept {
    try {
        auto text = std::format("lunebar {}: `{}` failed at {}:{}:{} — {}\n", kind, expr,
                                loc.file_name(), loc.line(), loc.function_name(), message);
        std::fputs(text.c_str(), stderr);
#if defined(LUNEBAR_HAS_STD_STACKTRACE) && LUNEBAR_HAS_STD_STACKTRACE
        auto trace = std::to_string(std::stacktrace::current());
        if (!trace.empty()) {
            std::fputs(trace.c_str(), stderr);
        }
#endif
    } catch (...) {
        std::fputs("lunebar assertion failed\n", stderr);
    }
    std::fflush(stderr);
    std::abort();
}

std::atomic<ViolationHandler> g_handler{&default_violation_handler};

} // namespace

void set_violation_handler(ViolationHandler handler) noexcept {
    g_handler.store(handler != nullptr ? handler : &default_violation_handler,
                    std::memory_order_release);
}

void handle_violation(std::string_view kind, std::string_view expr, std::string_view message,
                      std::source_location loc) noexcept {
    g_handler.load(std::memory_order_acquire)(kind, expr, message, loc);
    std::abort();
}

} // namespace lunebar::core
