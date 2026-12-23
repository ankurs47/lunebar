#include "lunebar/services/options.hpp"

#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <ranges>

namespace lunebar::services {

using contract::HostError;
using contract::HostErrorKind;
using std::chrono::milliseconds;

HostError action_failed(std::string_view service, std::string_view action,
                        std::string_view reason) {
    std::string shown(reason);
    // ASCII only: a locale's `toupper` could change the first byte of a multi-byte letter.
    if (!shown.empty() && shown[0] >= 'a' && shown[0] <= 'z') {
        shown[0] = static_cast<char>(shown[0] - 'a' + 'A');
    }
    return HostError::failed(std::format("{}: {}: {}", service, action, reason), std::move(shown));
}

HostError for_config(const HostError& error) {
    if (error.kind() == HostErrorKind::Invalid) {
        return HostError::usage(error.what());
    }
    return error;
}

namespace {

// Seconds as a duration that GLib timers can hold (a u32 of milliseconds); not NaN or negative.
std::optional<milliseconds> seconds_as_duration(double seconds, double least) {
    constexpr double most_milliseconds = std::numeric_limits<std::uint32_t>::max();
    if (!std::isfinite(seconds) || seconds < least || seconds * 1000.0 > most_milliseconds) {
        return std::nullopt;
    }
    return milliseconds(static_cast<std::int64_t>(std::llround(seconds * 1000.0)));
}

} // namespace

std::expected<milliseconds, std::string> linger(const contract::Value& value) {
    if (const auto seconds = value.as_f64()) {
        if (const auto duration = seconds_as_duration(*seconds, 0.0)) {
            return *duration;
        }
    }
    return std::unexpected("seconds, such as 10");
}

std::expected<milliseconds, std::string> interval(const contract::Value& value) {
    if (const auto seconds = value.as_f64()) {
        if (const auto duration = seconds_as_duration(*seconds, 1.0)) {
            return *duration;
        }
    }
    return std::unexpected("seconds, at least 1");
}

std::string unknown_option(std::span<const std::string_view> names) {
    if (names.empty()) {
        return "unknown option; it takes none";
    }
    std::string joined;
    for (const auto name : names | std::views::join_with(std::string_view(", "))) {
        joined += name;
    }
    return std::format("unknown option; options: {}", joined);
}

} // namespace lunebar::services
