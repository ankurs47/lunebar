#include "lunebar/services/brightness/backlight.hpp"

#include "lunebar/core/files.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <system_error>

namespace lunebar::services::brightness {

namespace fs = std::filesystem;

namespace {

std::optional<std::uint32_t> number_in(const fs::path& file) {
    try {
        const auto contents = core::read_text_file(file.string());
        if (!contents) {
            return std::nullopt;
        }
        const auto& text = *contents;
        std::uint32_t value = 0;
        const auto* const end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, value);
        // A trailing newline is fine; anything else after the digits is not a number.
        const bool clean = parsed.ec == std::errc() && std::all_of(parsed.ptr, end, [](char c) {
                               return c == '\n' || c == ' ';
                           });
        return clean ? std::optional(value) : std::nullopt;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

// The connector the backlight's device is, when the driver puts it under one (i915:
// `device -> ../../card1-eDP-1`).
std::optional<std::string> connector_of(const fs::path& dir) {
    std::error_code error;
    const auto device = fs::read_symlink(dir / "device", error);
    if (error || !device.has_filename()) {
        return std::nullopt;
    }
    return connector_name(device.filename().string());
}

bool is_connected(const fs::path& connector) {
    try {
        const auto status = core::read_text_file((connector / "status").string());
        return status && status->starts_with("connected");
    } catch (const std::exception&) {
        return false;
    }
}

// Otherwise (amdgpu, ACPI), the connected built-in panel.
std::optional<std::string> internal_connector(const fs::path& sys) {
    std::error_code error;
    std::vector<fs::directory_entry> entries;
    for (const auto& entry : fs::directory_iterator(sys / "class/drm", error)) {
        entries.push_back(entry);
    }
    std::ranges::sort(entries, {}, [](const auto& entry) { return entry.path().filename(); });
    for (const auto& entry : entries) {
        const auto name = connector_name(entry.path().filename().string());
        const bool internal = name && (name->starts_with("eDP-") || name->starts_with("LVDS-") ||
                                       name->starts_with("DSI-"));
        if (internal && is_connected(entry.path())) {
            return name;
        }
    }
    return std::nullopt;
}

std::optional<Backlight> read_one(const fs::path& sys, const std::string& name) {
    const auto dir = sys / "class/backlight" / name;
    const auto max = number_in(dir / "max_brightness");
    const auto raw = number_in(dir / "brightness");
    if (!max || *max == 0 || !raw) {
        return std::nullopt;
    }
    auto output = connector_of(dir);
    if (!output) {
        output = internal_connector(sys);
    }
    return Backlight{.name = name, .raw = *raw, .max = *max, .output = std::move(output)};
}

} // namespace

Display Backlight::display() const {
    return {.id = "backlight:" + name,
            .name = "Built-in display",
            .kind = Kind::Backlight,
            .level = percent_of(raw, max),
            .output = output};
}

std::vector<Backlight> read_backlights(const fs::path& sys) {
    std::error_code error;
    std::vector<std::string> names;
    for (const auto& entry : fs::directory_iterator(sys / "class/backlight", error)) {
        names.push_back(entry.path().filename().string());
    }
    std::ranges::sort(names);
    std::vector<Backlight> found;
    for (const auto& name : names) {
        if (auto backlight = read_one(sys, name)) {
            found.push_back(std::move(*backlight));
        }
    }
    return found;
}

std::optional<std::string> connector_name(std::string_view drm) {
    const auto dash = drm.find('-');
    if (dash == std::string_view::npos || !drm.starts_with("card")) {
        return std::nullopt;
    }
    const auto card = drm.substr(4, dash - 4);
    const bool numbered =
        !card.empty() && std::ranges::all_of(card, [](char c) { return c >= '0' && c <= '9'; });
    return numbered ? std::optional(std::string(drm.substr(dash + 1))) : std::nullopt;
}

std::uint32_t percent_of(std::uint32_t raw, std::uint32_t max) {
    const double level = std::round(static_cast<double>(raw) * 100.0 / std::max(max, 1U));
    return static_cast<std::uint32_t>(std::min(level, 100.0));
}

std::uint32_t raw_of(std::uint32_t percent, std::uint32_t max) {
    return static_cast<std::uint32_t>(
        std::round(static_cast<double>(std::min(percent, 100U)) * max / 100.0));
}

} // namespace lunebar::services::brightness
