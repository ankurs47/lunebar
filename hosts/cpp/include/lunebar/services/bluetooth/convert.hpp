#pragma once

#include "lunebar/platform/dbus/variant.hpp"
#include "lunebar/services/bluetooth/snapshot.hpp"

#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace lunebar::services::bluetooth {

inline constexpr std::string_view kAdapterInterface = "org.bluez.Adapter1";
inline constexpr std::string_view kDeviceInterface = "org.bluez.Device1";
inline constexpr std::string_view kBatteryInterface = "org.bluez.Battery1";

/// The adapter used out of BlueZ's objects (`path -> interface -> properties`, as
/// `dbus::Objects` tells them): the first by path (`hci0`).
[[nodiscard]] std::optional<std::string> adapter_path(const platform::dbus::Json& tree);

/// The snapshot the objects make, with `busy` the addresses Lunebar is acting on. A device found by
/// a scan with no name of its own (its alias is then its address) is left out: nothing tells it
/// apart.
[[nodiscard]] Snapshot snapshot_of(const platform::dbus::Json& tree,
                                   const std::set<std::string, std::less<>>& busy);

/// The object path of the device at `address` on the adapter.
[[nodiscard]] std::optional<std::string> device_path(const platform::dbus::Json& tree,
                                                     std::string_view address);

} // namespace lunebar::services::bluetooth
