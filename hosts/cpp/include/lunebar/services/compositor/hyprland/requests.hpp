#pragma once

// Commands as Hyprland requests, in the dispatch syntax of the config Hyprland runs: Lua
// (`hl.dsp.*`) or hyprlang's dispatchers. Ids are checked to be Hyprland's before they're written
// into a request, so nothing else can reach the Lua.

#include "lunebar/services/compositor/command.hpp"

#include <expected>
#include <string>

namespace lunebar::services::compositor::hyprland {

enum class Syntax : unsigned char { Hyprlang, Lua };

/// The request for `command`, or why there is none (an id that isn't Hyprland's).
[[nodiscard]] std::expected<std::string, std::string> request(const Command& command,
                                                              Syntax syntax);

} // namespace lunebar::services::compositor::hyprland
