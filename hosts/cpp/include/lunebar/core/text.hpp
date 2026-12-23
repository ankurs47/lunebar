#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace lunebar::core {

/// Whether `text` is well-formed UTF-8 (no overlongs, surrogates or values past U+10FFFF).
[[nodiscard]] bool is_valid_utf8(std::string_view text) noexcept;

/// `text` with each broken sequence replaced by U+FFFD, as a lossy decode does.
[[nodiscard]] std::string to_valid_utf8(std::string_view text);

/// `text` with `%XX` escapes decoded; nullopt when an escape is malformed.
[[nodiscard]] std::optional<std::string> percent_decode(std::string_view text);

} // namespace lunebar::core
