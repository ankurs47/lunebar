#pragma once

// An item's properties and the interface that has them. Apps implement either interface name, and
// some fail `GetAll` as a whole for one bad property: then they're read one at a time. An item that
// is gone or doesn't answer in time isn't asked again.

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/properties.hpp"

#include <array>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

namespace lunebar::services::tray {

inline constexpr std::array<std::string_view, 2> kItemInterfaces = {
    "org.kde.StatusNotifierItem", "org.freedesktop.StatusNotifierItem"};

struct ItemRead {
    std::string_view iface;
    platform::dbus::Properties properties;
};

/// Reads the item at `name` and `path`, asking `known` first. Fails `Missing` or `TimedOut` for an
/// item that is gone or silent (Electron hides its object and keeps its bus name), else with why
/// the last try failed.
[[nodiscard]] core::Task<ItemRead>
read_item(core::Scheduler& scheduler, platform::dbus::Connection connection, std::string name,
          std::string path, std::optional<std::string_view> known, std::stop_token stop);

} // namespace lunebar::services::tray
