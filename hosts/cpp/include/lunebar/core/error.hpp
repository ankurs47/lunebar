#pragma once

#include <cstdint>
#include <exception>
#include <expected>
#include <format>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace lunebar::core {

enum class ErrorKind : std::uint8_t {
    InvalidArgument,
    Cancelled,
    TimedOut,
    Failed,
};

class Error : public std::runtime_error {
public:
    Error(ErrorKind kind, const std::string& message, std::string reason = {});

    [[nodiscard]] ErrorKind kind() const noexcept { return kind_; }
    [[nodiscard]] const std::string& reason() const noexcept { return *reason_; }

    [[nodiscard]] static Error invalid_argument(const std::string& message,
                                                std::string reason = {}) {
        return {ErrorKind::InvalidArgument, message, std::move(reason)};
    }
    [[nodiscard]] static Error cancelled(const std::string& message = "cancelled",
                                         std::string reason = "Cancelled") {
        return {ErrorKind::Cancelled, message, std::move(reason)};
    }
    [[nodiscard]] static Error timed_out(const std::string& message = "timed out",
                                         std::string reason = "Timed out") {
        return {ErrorKind::TimedOut, message, std::move(reason)};
    }
    [[nodiscard]] static Error failed(const std::string& message, std::string reason = {}) {
        return {ErrorKind::Failed, message, std::move(reason)};
    }

private:
    ErrorKind kind_;
    std::shared_ptr<const std::string> reason_;
};

template <typename T> using Result = std::expected<T, Error>;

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
