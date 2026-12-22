#pragma once

#include "lunebar/core/error.hpp"

#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace lunebar::contract {

/// Error categories crossing the Lunebar host–JS boundary (`docs/design/host.md`).
enum class HostErrorKind : std::uint8_t {
    Invalid,
    Usage,
    Failed,
    Cancelled,
    Pick,
};

[[nodiscard]] constexpr std::string_view js_error_name(HostErrorKind kind) noexcept {
    switch (kind) {
    case HostErrorKind::Invalid:
    case HostErrorKind::Usage:
        return "TypeError";
    case HostErrorKind::Failed:
        return "Error";
    case HostErrorKind::Cancelled:
        return "AbortError";
    case HostErrorKind::Pick:
        return "PickError";
    }
    std::unreachable();
}

class HostError : public std::runtime_error {
public:
    HostError(HostErrorKind kind, const std::string& message, std::string reason = {});

    [[nodiscard]] HostErrorKind kind() const noexcept { return kind_; }
    [[nodiscard]] std::string_view js_name() const noexcept { return js_error_name(kind_); }
    [[nodiscard]] const std::string& reason() const noexcept { return *reason_; }

    [[nodiscard]] static HostError from_core(const core::Error& err);

    [[nodiscard]] static HostError invalid(const std::string& message, std::string reason = {}) {
        return {HostErrorKind::Invalid, message, std::move(reason)};
    }
    [[nodiscard]] static HostError usage(const std::string& message, std::string reason = {}) {
        return {HostErrorKind::Usage, message, std::move(reason)};
    }
    [[nodiscard]] static HostError failed(const std::string& message, std::string reason = {}) {
        return {HostErrorKind::Failed, message, std::move(reason)};
    }
    [[nodiscard]] static HostError cancelled(const std::string& message = "cancelled",
                                             std::string reason = "Cancelled") {
        return {HostErrorKind::Cancelled, message, std::move(reason)};
    }
    [[nodiscard]] static HostError pick(const std::string& message, std::string reason = {}) {
        return {HostErrorKind::Pick, message, std::move(reason)};
    }

private:
    HostErrorKind kind_;
    std::shared_ptr<const std::string> reason_;
};

template <typename T> using HostResult = std::expected<T, HostError>;

template <typename... Args>
[[noreturn]] void fail_host(HostErrorKind kind, std::format_string<Args...> fmt, Args&&... args) {
    throw HostError(kind, std::format(fmt, std::forward<Args>(args)...));
}

} // namespace lunebar::contract
