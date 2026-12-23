#pragma once

// Commands as Niri IPC requests (niri-ipc's `Request::Action`), one JSON line each.

#include "lunebar/services/compositor/command.hpp"

#include <expected>
#include <string>

namespace lunebar::services::compositor::niri {

/// The request line for `command`, or why there is none (an id that isn't Niri's).
[[nodiscard]] std::expected<std::string, std::string> request(const Command& command);

} // namespace lunebar::services::compositor::niri
