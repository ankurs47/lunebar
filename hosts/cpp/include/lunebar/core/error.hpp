#pragma once

#include <cstdint>
#include <exception>
#include <expected>
#include <format>
#include <string>
#include <type_traits>
#include <utility>

namespace lunebar::core {

enum class ErrorKind : std::uint8_t {
    InvalidArgument,
    Cancelled,
    TimedOut,
    /// What was asked of has no such method, object or owner: asking again won't help.
    Missing,
    Failed,
};

/// Owns its message (not a `std::runtime_error`, whose reference-counted string is shared between
/// copies and invisible to TSan): an `Error` copied to another thread shares nothing with the
/// original.
class Error : public std::exception {
public:
    Error(ErrorKind kind, std::string message) : kind_(kind), message_(std::move(message)) {}

    [[nodiscard]] ErrorKind kind() const noexcept { return kind_; }
    [[nodiscard]] const char* what() const noexcept override { return message_.c_str(); }

    [[nodiscard]] static Error invalid_argument(const std::string& message) {
        return {ErrorKind::InvalidArgument, message};
    }
    [[nodiscard]] static Error cancelled(const std::string& message = "cancelled") {
        return {ErrorKind::Cancelled, message};
    }
    [[nodiscard]] static Error timed_out(const std::string& message = "timed out") {
        return {ErrorKind::TimedOut, message};
    }
    [[nodiscard]] static Error missing(const std::string& message) {
        return {ErrorKind::Missing, message};
    }
    [[nodiscard]] static Error failed(const std::string& message) {
        return {ErrorKind::Failed, message};
    }

private:
    ErrorKind kind_;
    std::string message_;
};

template <typename T> using Result = std::expected<T, Error>;

template <typename... Args>
[[noreturn]] void fail(ErrorKind kind, std::format_string<Args...> fmt, Args&&... args) {
    throw Error(kind, std::format(fmt, std::forward<Args>(args)...));
}

/// Maps the exception being handled to an `Error` (an `Error` as is, anything else as `Failed`).
/// Call only from inside a `catch` block.
[[nodiscard]] Error current_exception_as_error();

/// Runs `fn` inside a `noexcept` boundary suitable for C callbacks, translating any thrown
/// exception to an `Error` handed to `on_error`.
template <typename Fn, typename OnError>
auto c_boundary(Fn&& fn, OnError&& on_error) noexcept -> std::invoke_result_t<Fn> {
    try {
        return std::forward<Fn>(fn)();
    } catch (...) {
        return std::forward<OnError>(on_error)(current_exception_as_error());
    }
}

} // namespace lunebar::core
