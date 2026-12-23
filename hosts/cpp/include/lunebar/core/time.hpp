#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace lunebar::core {

/// `format` (`strftime`, with glibc's extensions such as `%-d`, and GLib's `%f` and `%:z`) applied
/// to `unix_us`, microseconds since the epoch, in the zone named `zone` (an IANA name) or the local
/// one. Throws `Error::invalid_argument` for an unknown zone, a format with a NUL, or a time
/// outside years 1 to 9999.
[[nodiscard]] std::string format_time(std::string_view format, std::int64_t unix_us,
                                      std::optional<std::string_view> zone);

} // namespace lunebar::core
