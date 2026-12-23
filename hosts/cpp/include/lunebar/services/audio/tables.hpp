#pragma once

#include "lunebar/services/audio/snapshot.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>

namespace lunebar::services::audio {

/// A stream and the index of the sink or source it is on.
struct Placed {
    Stream stream;
    std::uint32_t at = 0;
};

/// What the Pulse backend has heard, by the server's indexes, and the snapshot made from it:
/// streams name their device by index, which becomes the device's name here, and recordings from
/// monitor sources (level meters, visualisers) are left out.
struct Tables {
    std::optional<std::string> default_sink;
    std::optional<std::string> default_source;
    std::map<std::uint32_t, Device> sinks;
    /// Sources that are not monitors.
    std::map<std::uint32_t, Device> sources;
    std::set<std::uint32_t> monitors;
    std::map<std::uint32_t, Placed> streams;
    std::map<std::uint32_t, Placed> recordings;

    [[nodiscard]] Snapshot snapshot(bool available) const;
};

} // namespace lunebar::services::audio
