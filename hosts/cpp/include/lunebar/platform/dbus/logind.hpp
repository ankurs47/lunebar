#pragma once

#include "lunebar/platform/dbus/call.hpp"

namespace lunebar::platform::dbus::logind {

/// logind's bus name, shared by the power service and the backlight writes.
inline constexpr auto kName = "org.freedesktop.login1";

/// Its manager: the system actions, and the `Can*` questions about them.
[[nodiscard]] inline Object manager() {
    return {.name = kName,
            .path = "/org/freedesktop/login1",
            .iface = "org.freedesktop.login1.Manager"};
}

/// The caller's own session, whose `Lock` tells its locker.
[[nodiscard]] inline Object session() {
    return {.name = kName,
            .path = "/org/freedesktop/login1/session/auto",
            .iface = "org.freedesktop.login1.Session"};
}

} // namespace lunebar::platform::dbus::logind
