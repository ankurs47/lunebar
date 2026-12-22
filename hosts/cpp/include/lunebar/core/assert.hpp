#pragma once

#include <source_location>
#include <string_view>

namespace lunebar::core {

using ViolationHandler = void (*)(std::string_view kind, std::string_view expr,
                                  std::string_view message, std::source_location loc) noexcept;

void set_violation_handler(ViolationHandler handler) noexcept;

[[noreturn]] void
handle_violation(std::string_view kind, std::string_view expr, std::string_view message,
                 std::source_location loc = std::source_location::current()) noexcept;

} // namespace lunebar::core

#define LUNEBAR_PRE(expr, msg)                                                                     \
    do {                                                                                           \
        if (!(expr)) [[unlikely]] {                                                                \
            ::lunebar::core::handle_violation("precondition", #expr, (msg),                        \
                                              std::source_location::current());                    \
        }                                                                                          \
    } while (false)

#define LUNEBAR_ASSERT(expr, msg)                                                                  \
    do {                                                                                           \
        if (!(expr)) [[unlikely]] {                                                                \
            ::lunebar::core::handle_violation("assertion", #expr, (msg),                           \
                                              std::source_location::current());                    \
        }                                                                                          \
    } while (false)
