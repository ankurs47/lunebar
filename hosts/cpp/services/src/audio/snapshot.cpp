#include "lunebar/services/audio/snapshot.hpp"

#include <algorithm>
#include <format>

namespace lunebar::services::audio {

namespace {

template <typename Item, typename Id, typename Change>
void with(std::vector<Item>& list, const Id& id, Change change) {
    if (const auto found = std::ranges::find(list, id, &Item::id); found != list.end()) {
        change(*found);
    }
}

// What the server would have, once it confirmed `request`.
void apply(Snapshot& snapshot, const Request& request) {
    const auto& target = request.target;
    const auto change = [&](auto& item) {
        switch (request.type) {
        case Request::Type::Volume:
            item.volume = request.volume;
            break;
        case Request::Type::Mute:
            item.muted = request.muted;
            break;
        case Request::Type::Port:
            if constexpr (requires { item.port; }) {
                item.port = request.text;
            }
            break;
        case Request::Type::Move:
            if constexpr (requires { item.device; }) {
                item.device = request.text;
            }
            break;
        case Request::Type::MakeDefault:
            break;
        }
    };
    if (request.type == Request::Type::MakeDefault) {
        (target.kind == Kind::Sink ? snapshot.default_sink : snapshot.default_source) = target.name;
        return;
    }
    switch (target.kind) {
    case Kind::Sink:
        with(snapshot.sinks, target.name, change);
        break;
    case Kind::Source:
        with(snapshot.sources, target.name, change);
        break;
    case Kind::Stream:
        with(snapshot.streams, target.index, change);
        break;
    case Kind::Recording:
        with(snapshot.recordings, target.index, change);
        break;
    }
}

// A float as it reads in a log: `55.0`.
std::string level_text(double level) {
    auto shown = std::format("{}", level);
    if (shown.find_first_of(".en") == std::string::npos) {
        shown += ".0";
    }
    return shown;
}

std::string target_text(const Target& target) {
    switch (target.kind) {
    case Kind::Sink:
        return std::format("Sink(\"{}\")", target.name);
    case Kind::Source:
        return std::format("Source(\"{}\")", target.name);
    case Kind::Stream:
        return std::format("Stream({})", target.index);
    case Kind::Recording:
        return std::format("Recording({})", target.index);
    }
    return {};
}

} // namespace

std::string describe(const Request& request) {
    const auto target = target_text(request.target);
    switch (request.type) {
    case Request::Type::Volume:
        return std::format("Volume({}, {})", target, level_text(request.volume));
    case Request::Type::Mute:
        return std::format("Mute({}, {})", target, request.muted);
    case Request::Type::Port:
        return std::format("Port({}, \"{}\")", target, request.text);
    case Request::Type::MakeDefault:
        return std::format("MakeDefault({})", target);
    case Request::Type::Move:
        return std::format("Move({}, \"{}\")", target, request.text);
    }
    return {};
}

Write FakeBackend::send(Request request) {
    record(request);
    update([&](Snapshot& snapshot) { apply(snapshot, request); });
    return nothing_sent();
}

} // namespace lunebar::services::audio
