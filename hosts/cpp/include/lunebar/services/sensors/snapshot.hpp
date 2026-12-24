#pragma once

#include "lunebar/services/source.hpp"

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::sensors {

/// How often to read, until `services.sensors.interval` says.
inline constexpr std::chrono::milliseconds kDefaultInterval{2000};

enum class Kind { Temperature, Fan, Voltage, Current, Power };

inline constexpr Kind kKinds[] = {Kind::Temperature, Kind::Fan, Kind::Voltage, Kind::Current,
                                  Kind::Power};

[[nodiscard]] constexpr std::string_view name_of(Kind kind) noexcept {
    switch (kind) {
    case Kind::Temperature:
        return "temperature";
    case Kind::Fan:
        return "fan";
    case Kind::Voltage:
        return "voltage";
    case Kind::Current:
        return "current";
    case Kind::Power:
        return "power";
    }
    return "temperature";
}

/// One input of a chip, in °C, rpm, V, A or W.
struct Reading {
    /// `<chip>/<input>`: `k10temp/temp1`; the chip with `@<device>` when two share a name.
    std::string id;
    /// The chip's name: `k10temp`, `amdgpu`, `nvme`.
    std::string chip;
    /// The driver's label (`Tctl`), else the input's name (`temp1`).
    std::string label;
    Kind kind = Kind::Temperature;
    double value = 0.0;
    /// `_max`, or a power's `_cap`.
    std::optional<double> high;
    std::optional<double> critical;

    [[nodiscard]] bool operator==(const Reading&) const = default;
};

/// The last readings, chips by name, each chip's by kind then number.
struct Snapshot {
    std::vector<Reading> readings;

    [[nodiscard]] bool operator==(const Snapshot&) const = default;
};

/// Followed while its feed runs.
class Backend : public Source<Snapshot, bool> {
public:
    /// How often to read (`services.sensors.interval`).
    virtual void set_interval(std::chrono::milliseconds every) = 0;
};

/// A backend for tests and `lunebar --test`: the test sets the readings and reads back whether
/// they are followed. Its requests are the intervals set, in seconds.
class FakeBackend final : public FakeSource<Backend, Snapshot, bool, double> {
public:
    void set_interval(std::chrono::milliseconds every) override {
        record(std::chrono::duration<double>(every).count());
    }
};

} // namespace lunebar::services::sensors
