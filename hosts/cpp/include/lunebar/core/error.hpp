#pragma once

#include <cstdint>
#include <exception>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace lunebar::core {

enum class ErrorKind : std::uint8_t {
    Invalid,
    Usage,
    Failed,
    Cancelled,
    Pick,
};

[[nodiscard]] constexpr std::string_view error_js_name(ErrorKind kind) noexcept {
    switch (kind) {
    case ErrorKind::Invalid:
    case ErrorKind::Usage:
        return "TypeError";
    case ErrorKind::Failed:
        return "Error";
    case ErrorKind::Cancelled:
        return "AbortError";
    case ErrorKind::Pick:
        return "PickError";
    }
    return "Error";
}

class Error : public std::runtime_error {
public:
    Error(ErrorKind kind, std::string message, std::string reason = {});

    [[nodiscard]] ErrorKind kind() const noexcept { return kind_; }
    [[nodiscard]] std::string_view js_name() const noexcept { return error_js_name(kind_); }
    [[nodiscard]] const std::string& reason() const noexcept { return reason_; }

    [[nodiscard]] static Error invalid(std::string message, std::string reason = {}) {
        return {ErrorKind::Invalid, std::move(message), std::move(reason)};
    }
    [[nodiscard]] static Error usage(std::string message, std::string reason = {}) {
        return {ErrorKind::Usage, std::move(message), std::move(reason)};
    }
    [[nodiscard]] static Error failed(std::string message, std::string reason = {}) {
        return {ErrorKind::Failed, std::move(message), std::move(reason)};
    }
    [[nodiscard]] static Error cancelled(std::string message = "cancelled",
                                         std::string reason = "Cancelled") {
        return {ErrorKind::Cancelled, std::move(message), std::move(reason)};
    }
    [[nodiscard]] static Error pick(std::string message, std::string reason = {}) {
        return {ErrorKind::Pick, std::move(message), std::move(reason)};
    }

private:
    ErrorKind kind_;
    std::string reason_;
};

template <typename... Args>
[[noreturn]] void fail(ErrorKind kind, std::format_string<Args...> fmt, Args&&... args) {
    throw Error(kind, std::format(fmt, std::forward<Args>(args)...));
}

/// Runs `fn` inside a `noexcept` boundary suitable for C callbacks, translating any thrown
/// exception to an `Error` handed to `on_error`.
template <typename Fn, typename OnError>
auto c_boundary(Fn&& fn, OnError&& on_error) noexcept -> std::invoke_result_t<Fn> {
    using Result = std::invoke_result_t<Fn>;
    try {
        return std::forward<Fn>(fn)();
    } catch (const Error& err) {
        if constexpr (std::is_void_v<Result>) {
            std::forward<OnError>(on_error)(err);
        } else {
            return std::forward<OnError>(on_error)(err);
        }
    } catch (const std::exception& exc) {
        Error wrapped = Error::failed(exc.what());
        if constexpr (std::is_void_v<Result>) {
            std::forward<OnError>(on_error)(wrapped);
        } else {
            return std::forward<OnError>(on_error)(wrapped);
        }
    } catch (...) {
        Error wrapped = Error::failed("unknown C++ exception");
        if constexpr (std::is_void_v<Result>) {
            std::forward<OnError>(on_error)(wrapped);
        } else {
            return std::forward<OnError>(on_error)(wrapped);
        }
    }
}

} // namespace lunebar::core
