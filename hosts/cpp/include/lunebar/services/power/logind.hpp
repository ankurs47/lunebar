#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/services/power/snapshot.hpp"

#include <string_view>

namespace lunebar::services::power::logind {

/// Whether logind's answer to a `Can*` question lets the user do it: "challenge" means polkit
/// asks first, which still lets them.
[[nodiscard]] constexpr bool permits(std::string_view answer) noexcept {
    return answer == "yes" || answer == "challenge";
}

/// What logind allows; all false when it cannot be asked.
[[nodiscard]] core::Task<Can> can(core::Scheduler& scheduler, platform::dbus::Bus bus,
                                  std::stop_token stop);

/// Runs `action`: Lock goes to the caller's session, which tells its locker; the rest go to the
/// manager, asking polkit interactively where it would. Throws `core::Error` with a reason a
/// person can read.
[[nodiscard]] Write act(core::Scheduler& scheduler, platform::dbus::Bus bus, Action action);

} // namespace lunebar::services::power::logind
