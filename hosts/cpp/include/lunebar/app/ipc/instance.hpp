#pragma once

#include "lunebar/app/ipc/lock.hpp"
#include "lunebar/app/ipc/paths.hpp"

#include <chrono>
#include <expected>
#include <string>

namespace lunebar::app::ipc {

/// How long `--replace` waits for the bar it replaces to quit.
inline constexpr std::chrono::seconds kReplaceWait{5};

/// Takes the display's lock. With one held by another bar: refused, naming its pid, unless
/// `replace`, which asks that bar to quit and waits for `wait` at most for its lock.
[[nodiscard]] std::expected<InstanceLock, std::string>
claim(const Paths& paths, bool replace, std::chrono::milliseconds wait = kReplaceWait);

} // namespace lunebar::app::ipc
