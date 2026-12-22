#pragma once

#include <string>
#include <string_view>

namespace lunebar::core {

/// `path` without `.` and `..` segments or repeated slashes; a leading slash stays, and `..` past
/// the root is dropped.
[[nodiscard]] std::string normalize_path(std::string_view path);

} // namespace lunebar::core
