#pragma once

#include "lunebar/services/sensors/snapshot.hpp"

#include <filesystem>
#include <vector>

namespace lunebar::services::sensors {

/// Every chip's readings under `root` (`/sys/class/hwmon`), found by its `name` file (the `hwmonN`
/// numbers change between boots): temperatures, fans, voltages, currents and power, in °C, rpm, V,
/// A and W. Chips come by name then device, readings by kind then number. A chip or an input that
/// cannot be read is skipped alone; the rest stand.
[[nodiscard]] std::vector<Reading> read_hwmon(const std::filesystem::path& root);

} // namespace lunebar::services::sensors
