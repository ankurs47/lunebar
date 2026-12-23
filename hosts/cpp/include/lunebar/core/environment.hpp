#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace lunebar::core {

/// An environment variable's value, if set: the process's (`process_environment`), or a test's own.
using Environment = std::function<std::optional<std::string>(std::string_view)>;

/// The process's environment.
[[nodiscard]] Environment process_environment();

} // namespace lunebar::core
