#include "lunebar/core/time.hpp"

#include "lunebar/core/error.hpp"

#include <chrono>
#include <ctime>
#include <exception>
#include <format>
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
    const auto local_seconds = seconds + info.offset.count();
    if (local_seconds < kFirstSecond || local_seconds > kLastSecond) {
        fail(ErrorKind::InvalidArgument, "time out of range");
    }
    const auto local = static_cast<std::time_t>(local_seconds);
    std::tm parts{};
    if (gmtime_r(&local, &parts) == nullptr) {
        fail(ErrorKind::InvalidArgument, "time out of range");
    }
    parts.tm_gmtoff = info.offset.count();
    parts.tm_isdst = info.save.count() != 0 ? 1 : 0;
    return parts;
}

// The offset as GLib writes `%:z` (`+HH:MM`), `%::z` (`+HH:MM:SS`) and `%:::z` (`+HH`, with
// `:MM` only when the minutes are not zero).
std::string colon_offset(std::int64_t offset, std::size_t colons) {
    const auto total = offset < 0 ? -offset : offset;
    const auto sign = offset < 0 ? '-' : '+';
    const auto hours = total / 3600;
    const auto minutes = total / 60 % 60;
    if (colons == 1) {
        return std::format("{}{:02}:{:02}", sign, hours, minutes);
    }
    if (colons == 2) {
        return std::format("{}{:02}:{:02}:{:02}", sign, hours, minutes, total % 60);
    }
    return minutes == 0 ? std::format("{}{:02}", sign, hours)
                        : std::format("{}{:02}:{:02}", sign, hours, minutes);
}

// The length of the directive at the start of `rest` (after its `%`): glibc's flags, a width,
// GLib's colons, and the conversion character; the whole of `rest` if it has none.
struct Directive {
    std::size_t length;
    std::size_t colons;
    char conversion;
};

Directive directive_at(std::string_view rest) {
    std::size_t at = rest.find_first_not_of("-_0^#");
    at = at == std::string_view::npos ? rest.size() : at;
    while (at < rest.size() && rest[at] >= '0' && rest[at] <= '9') {
        ++at;
    }
    std::size_t colons = 0;
    while (at < rest.size() && rest[at] == ':' && colons < 3) {
        ++at;
        ++colons;
    }
    // `E` and `O` modifiers come before the conversion.
    if (at < rest.size() && (rest[at] == 'E' || rest[at] == 'O')) {
        ++at;
    }
    return {.length = at < rest.size() ? at + 1 : rest.size(),
            .colons = colons,
            .conversion = at < rest.size() ? rest[at] : '\0'};
}

// The directives GLib's formatter has and libc's lacks or gets wrong, written out: `%f`
// (microseconds), `%:z` and `%s` (libc's reads the process zone, not the one asked for). The rest
// are left for strftime; `%%` stays whole so `%%f` is literal.
std::string expand_directives(std::string_view format, std::int64_t seconds, std::int64_t micros,
                              std::int64_t offset) {
    std::string out;
    for (std::size_t i = 0; i < format.size(); ++i) {
        if (format[i] != '%') {
            out += format[i];
            continue;
        }
        const auto spec = directive_at(format.substr(i + 1));
        const auto text = format.substr(i, spec.length + 1);
        if (spec.conversion == 'f' && text == "%f") {
            out += std::format("{:06}", micros);
        } else if (spec.conversion == 's' && spec.colons == 0) {
            out += std::to_string(seconds);
        } else if (spec.conversion == 'z' && spec.colons > 0) {
            out += colon_offset(offset, spec.colons);
        } else {
            out += text;
        }
        i += spec.length;
    }
    return out;
}

// The longest result kept: a padded field such as `%100000Y` is no use in a bar.
constexpr std::size_t kLongestResult = 1U << 20;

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

    const auto micros = ((unix_us % kMicrosPerSecond) + kMicrosPerSecond) % kMicrosPerSecond;
    // A leading "x" keeps the result from being empty, which strftime reports as 0 like "too
    // small". Leading, so a trailing `%` or modifier cannot join it into a directive.
    const auto pattern = 'x' + expand_directives(format, seconds, micros, info.offset.count());
    std::string out;
    for (std::size_t size = 256; size <= kLongestResult; size *= 2) {
        out.resize(size);
        const auto written = std::strftime(out.data(), out.size(), pattern.c_str(), &parts);
        if (written != 0) {
            out.resize(written);
            return out.substr(1);
        }
    }
    fail(ErrorKind::InvalidArgument, "the formatted time is too long");
}

} // namespace lunebar::core
