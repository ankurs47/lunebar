#pragma once

// Commands as Sway commands (sway(5)), run with `kRunCommand`.

#include "lunebar/services/compositor/command.hpp"

#include <expected>
#include <functional>
#include <optional>
#include <string>

namespace lunebar::services::compositor::sway {

/// The name of a workspace id: Sway's commands name workspaces, not ids.
using WorkspaceNames = std::function<std::optional<std::string>(const std::string& id)>;

/// The Sway command for `command`, or why there is none.
[[nodiscard]] std::expected<std::string, std::string> request(const Command& command,
                                                              const WorkspaceNames& names);

} // namespace lunebar::services::compositor::sway
