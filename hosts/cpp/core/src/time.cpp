#include "lunebar/core/time.hpp"

#include "lunebar/core/error.hpp"

#include <chrono>
#include <ctime>
#include <exception>
#include <stdexcept>

namespace lunebar::core {

namespace {

// 0001-01-01 and 9999-12-31 23:59:59 UTC: what a four-digit year holds.
constexpr std::int64_t kFirstSecond = -62'135'596'800;
constexpr std::int64_t kLastSecond = 253'402'300'799;
constexpr std::int64_t kMicrosPerSecond = 1'000'000;

const std::chrono::time_zone& zone_named(std::optional<std::string_view> name) {
    if (!name) {
        return *std::chrono::current_zone();
    }
    try {
        return *std::chrono::locate_zone(*name);
    } catch (const std::runtime_error&) {
        fail(ErrorKind::InvalidArgument, "unknown time zone '{}'", *name);
    }
}

std::int64_t whole_seconds(std::int64_t unix_us) {
    // Floor, so a time before the epoch keeps its fraction out of the seconds.
    const auto seconds = unix_us / kMicrosPerSecond - (unix_us % kMicrosPerSecond < 0 ? 1 : 0);
    if (seconds < kFirstSecond || seconds > kLastSecond) {
        fail(ErrorKind::InvalidArgument, "time out of range");
    }
    return seconds;
}

std::tm broken_down(std::int64_t seconds, const std::chrono::sys_info& info) {
    const auto local = static_cast<std::time_t>(seconds + info.offset.count());
    std::tm parts{};
    if (gmtime_r(&local, &parts) == nullptr) {
        fail(ErrorKind::InvalidArgument, "time out of range");
    }
    parts.tm_gmtoff = info.offset.count();
    parts.tm_isdst = info.save.count() != 0 ? 1 : 0;
    return parts;
}

} // namespace

std::string format_time(std::string_view format, std::int64_t unix_us,
                        std::optional<std::string_view> zone) {
    if (format.find('\0') != std::string_view::npos) {
        fail(ErrorKind::InvalidArgument, "bad format");
    }
    const auto seconds = whole_seconds(unix_us);
    const auto info =
        zone_named(zone).get_info(std::chrono::sys_seconds{std::chrono::seconds{seconds}});
    auto parts = broken_down(seconds, info);
    parts.tm_zone = info.abbrev.c_str();

    const std::string pattern(format);
    std::string out;
    // strftime returns 0 both for "too small" and for an empty result, so grow to a bound.
    for (std::size_t size = 256; size <= pattern.size() * 64 + 256; size *= 4) {
        out.resize(size);
        const auto written = std::strftime(out.data(), out.size(), pattern.c_str(), &parts);
        if (written != 0) {
            out.resize(written);
            return out;
        }
    }
    return {};
}

} // namespace lunebar::core
