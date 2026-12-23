#include "lunebar/services/audio/writes.hpp"

#include "lunebar/contract/host_error.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace lunebar::services::audio {

using contract::HostError;
using contract::Value;

namespace {

struct Writable {
    Part part;
    /// Of the default microphone.
    bool mic;
};

// The part a write to `field` of an item in `list` (the service itself without one) changes.
std::optional<Writable> writable(std::optional<std::string_view> list, std::string_view field) {
    if (!list) {
        if (field == "volume") {
            return Writable{Part::Volume, false};
        }
        if (field == "muted") {
            return Writable{Part::Muted, false};
        }
        if (field == "mic_volume") {
            return Writable{Part::Volume, true};
        }
        if (field == "mic_muted") {
            return Writable{Part::Muted, true};
        }
        return std::nullopt;
    }
    if (*list != "sinks" && *list != "sources" && *list != "streams" && *list != "recordings") {
        return std::nullopt;
    }
    const bool device = *list == "sinks" || *list == "sources";
    if (field == "port" && device) {
        return Writable{Part::Port, false};
    }
    if (field == "volume") {
        return Writable{Part::Volume, false};
    }
    if (field == "muted") {
        return Writable{Part::Muted, false};
    }
    return std::nullopt;
}

std::string default_of(const std::optional<std::string>& device, std::string_view what) {
    if (!device) {
        throw HostError::invalid(std::format("audio: no default {}", what));
    }
    return *device;
}

Value number(const std::optional<double>& value) {
    return value ? Value(*value) : Value();
}

Value text(const std::optional<std::string>& value) {
    return value ? Value(*value) : Value();
}

template <typename Item> const Item* find(const std::vector<Item>& list, const auto& id) {
    const auto found = std::ranges::find(list, id, &Item::id);
    return found == list.end() ? nullptr : &*found;
}

Value of_device(const Device* device, Part part) {
    if (device == nullptr) {
        return {};
    }
    switch (part) {
    case Part::Volume:
        return number(device->volume);
    case Part::Muted:
        return Value(device->muted);
    case Part::Port:
        return text(device->port);
    }
    return {};
}

Value of_stream(const Stream* stream, Part part) {
    if (stream == nullptr) {
        return {};
    }
    switch (part) {
    case Part::Volume:
        return number(stream->volume);
    case Part::Muted:
        return Value(stream->muted);
    case Part::Port:
        return {};
    }
    return {};
}

} // namespace

Target stream_target(bool playback, const Value& id, std::string_view what) {
    const auto index = id.as_i64();
    if (!index || *index < 0 || *index > std::numeric_limits<std::uint32_t>::max()) {
        throw HostError::invalid(std::format("audio: {}: a stream id", what));
    }
    const auto value = static_cast<std::uint32_t>(*index);
    return playback ? Target::stream(value) : Target::recording(value);
}

WriteTarget write_target(const Snapshot& snapshot, std::optional<std::string_view> list,
                         const Value& id, std::string_view field) {
    const auto unknown = [&] {
        return HostError::invalid(std::format("audio: {} isn't writable", field));
    };
    // The field is checked first: a bad one is never about a missing default device.
    const auto found = writable(list, field);
    if (!found) {
        throw unknown();
    }
    const auto device_id = [&] {
        const auto name = id.as_str();
        if (!name) {
            throw unknown();
        }
        return std::string(*name);
    };
    Target target;
    if (!list) {
        target = found->mic ? Target::source(default_of(snapshot.default_source, "source"))
                            : Target::sink(default_of(snapshot.default_sink, "sink"));
    } else if (*list == "sinks") {
        target = Target::sink(device_id());
    } else if (*list == "sources") {
        target = Target::source(device_id());
    } else {
        target = stream_target(*list == "streams", id, field);
    }
    return {.target = std::move(target), .part = found->part};
}

std::optional<Value> checked(Part part, const Value& value, double max_volume) {
    switch (part) {
    case Part::Volume: {
        const auto level = value.as_f64();
        if (!level || std::isnan(*level)) {
            return std::nullopt;
        }
        return Value(std::clamp(*level, 0.0, max_volume));
    }
    case Part::Muted: {
        const auto muted = value.as_bool();
        return muted ? std::optional(Value(*muted)) : std::nullopt;
    }
    case Part::Port: {
        const auto port = value.as_str();
        return port ? std::optional(Value(std::string(*port))) : std::nullopt;
    }
    }
    return std::nullopt;
}

std::string_view expected(Part part) noexcept {
    switch (part) {
    case Part::Volume:
        return "a level from 0 to 100";
    case Part::Muted:
        return "true or false";
    case Part::Port:
        return "a port id";
    }
    return "";
}

Value current(const Snapshot& snapshot, const Target& target, Part part) {
    switch (target.kind) {
    case Kind::Sink:
        return of_device(find(snapshot.sinks, target.name), part);
    case Kind::Source:
        return of_device(find(snapshot.sources, target.name), part);
    case Kind::Stream:
        return of_stream(find(snapshot.streams, target.index), part);
    case Kind::Recording:
        return of_stream(find(snapshot.recordings, target.index), part);
    }
    return {};
}

} // namespace lunebar::services::audio
