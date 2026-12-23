#pragma once

#include "lunebar/core/task.hpp"
#include "lunebar/services/network/model.hpp"

#include <functional>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace lunebar::services::network {

/// What joining and forgetting a Wi-Fi network ask of a connection manager's profiles, apart from
/// the D-Bus it goes over, so a fake stands in for it in tests. Each call fails with an error a
/// person can read.
class ProfileCalls {
public:
    virtual ~ProfileCalls() = default;

    /// Adds a profile from `settings` and starts it: its path and the active connection's.
    [[nodiscard]] virtual core::Task<std::pair<std::string, std::string>>
    add_and_activate(AllSettings settings) = 0;
    /// Starts the saved profile at `profile`: the active connection's path.
    [[nodiscard]] virtual core::Task<std::string> activate(std::string profile) = 0;
    [[nodiscard]] virtual core::Task<void> remove(std::string profile) = 0;
};

/// What a join starts: the saved profile at a path, or a new one from settings.
using JoinTarget = std::variant<std::string, AllSettings>;

/// Waits for the active connection at a path to be up.
using WaitActive = std::function<core::Task<void>(std::string active)>;

/// Starts `target` and ends as `wait` does for the active connection's path. A new profile whose
/// activation failed is deleted: it is saved, and would read as a known network, so a retry would
/// activate it without asking for a password again.
[[nodiscard]] core::Task<void> join(std::shared_ptr<ProfileCalls> calls, JoinTarget target,
                                    WaitActive wait);

/// Deletes each of `profiles`, going on past one that can't be deleted; fails after, saying how
/// many stayed.
[[nodiscard]] core::Task<void> remove_all(std::shared_ptr<ProfileCalls> calls,
                                          std::vector<std::string> profiles);

} // namespace lunebar::services::network
