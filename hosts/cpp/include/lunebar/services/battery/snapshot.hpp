#pragma once

#include "lunebar/services/source.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::battery {

/// One UPower device, with UPower's numbers already named.
struct Device {
    /// Its D-Bus path.
    std::string id;
    /// "battery", "mouse", "keyboard", "line_power" for the AC adapter, ...
    std::string_view kind = "unknown";
    bool present = false;
    /// Its model, if it says.
    std::optional<std::string> name;
    std::optional<double> percent;
    /// "charging", "discharging", "full", "not_charging", "empty" or "unknown".
    std::string_view state = "unknown";
    /// Seconds; none when UPower does not know.
    std::optional<double> time_to_empty;
    std::optional<double> time_to_full;
    /// Watts; none when unknown.
    std::optional<double> rate;
    std::optional<std::string> icon;

    [[nodiscard]] bool operator==(const Device&) const = default;
};

/// What UPower last told the backend. Kept while stopped: a feed that stops keeps its values.
struct Snapshot {
    bool on_battery = false;
    /// The display device; none while UPower is not running.
    std::optional<Device> display;
    /// Every other device, in the order UPower listed them.
    std::vector<Device> devices;

    [[nodiscard]] bool operator==(const Snapshot&) const = default;
};

/// Follows UPower while its `Follow` holds.
using Backend = Source<Snapshot, bool>;

/// A backend for tests and `lunebar --test`.
using FakeBackend = FakeSource<Backend, Snapshot, bool>;

} // namespace lunebar::services::battery
