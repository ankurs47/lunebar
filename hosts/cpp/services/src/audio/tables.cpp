#include "lunebar/services/audio/tables.hpp"

#include <algorithm>
#include <ranges>

namespace lunebar::services::audio {

namespace {

using Devices = std::map<std::uint32_t, Device>;

std::vector<Device> by_name(const Devices& devices) {
    auto list = devices | std::views::values | std::ranges::to<std::vector>();
    std::ranges::sort(list, [](const Device& a, const Device& b) {
        return std::tie(a.name, a.id) < std::tie(b.name, b.id);
    });
    return list;
}

// Devices something is plugged into, and the default where it can't tell (a laptop's built-in
// mic). The server's default alone doesn't count: pipewire-pulse names one with every jack empty.
std::vector<Device> listed(const Devices& devices, const std::optional<std::string>& fallback) {
    const auto counts = [&](const Device& device) {
        switch (device.plugged) {
        case Plugged::Yes:
            return true;
        case Plugged::Unknown:
            return fallback == device.id;
        case Plugged::No:
            return false;
        }
        return false;
    };
    auto list = by_name(devices);
    std::erase_if(list, [&](const Device& device) { return !counts(device); });
    return list;
}

// The default if it is listed, else the first listed.
std::optional<std::string> standing_in(const std::vector<Device>& list,
                                       const std::optional<std::string>& fallback) {
    if (fallback && std::ranges::contains(list, *fallback, &Device::id)) {
        return fallback;
    }
    return list.empty() ? std::nullopt : std::optional(list.front().id);
}

Stream placed(const Devices& devices, const Placed& stream) {
    auto result = stream.stream;
    if (const auto device = devices.find(stream.at); device != devices.end()) {
        result.device = device->second.id;
    }
    return result;
}

} // namespace

Snapshot Tables::snapshot(bool available) const {
    Snapshot result;
    result.available = available;
    result.sinks = listed(sinks, default_sink);
    result.sources = listed(sources, default_source);
    result.default_sink = standing_in(result.sinks, default_sink);
    result.default_source = standing_in(result.sources, default_source);
    for (const auto& stream : streams | std::views::values) {
        result.streams.push_back(placed(sinks, stream));
    }
    for (const auto& recording : recordings | std::views::values) {
        if (!monitors.contains(recording.at)) {
            result.recordings.push_back(placed(sources, recording));
        }
    }
    return result;
}

} // namespace lunebar::services::audio
