#pragma once

#include "lunebar/services/brightness/snapshot.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::services::brightness {

/// One laptop backlight as sysfs shows it, with its raw level and range.
struct Backlight {
    std::string name;
    std::uint32_t raw = 0;
    std::uint32_t max = 0;
    std::optional<std::string> output;

    [[nodiscard]] Display display() const;
    [[nodiscard]] bool operator==(const Backlight&) const = default;
};

/// The backlights under `sys` (normally `/sys`), by name; none when it cannot be read. Each read
/// is a few bytes, cheap enough to poll each second.
[[nodiscard]] std::vector<Backlight> read_backlights(const std::filesystem::path& sys);

/// `card1-eDP-1` -> `eDP-1`, the name the compositor gives the output.
[[nodiscard]] std::optional<std::string> connector_name(std::string_view drm);

/// A raw level as 0-100.
[[nodiscard]] std::uint32_t percent_of(std::uint32_t raw, std::uint32_t max);
/// A 0-100 level as a raw one.
[[nodiscard]] std::uint32_t raw_of(std::uint32_t percent, std::uint32_t max);

} // namespace lunebar::services::brightness
