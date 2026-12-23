#include "lunebar/services/media/convert.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace lunebar::services::media {

using platform::dbus::Json;

namespace {

const Json* member(const Json& object, std::string_view name) {
    if (!object.is_object()) {
        return nullptr;
    }
    const auto found = object.find(name);
    return found == object.end() ? nullptr : &*found;
}

// A string property, unless empty.
std::optional<std::string> text(const Json& object, std::string_view name) {
    const auto* const found = member(object, name);
    if (found == nullptr || !found->is_string() || found->get<std::string>().empty()) {
        return std::nullopt;
    }
    return found->get<std::string>();
}

bool flag(const Json& object, std::string_view name) {
    const auto* const found = member(object, name);
    return found != nullptr && found->is_boolean() && found->get<bool>();
}

std::optional<double> number(const Json& object, std::string_view name) {
    const auto* const found = member(object, name);
    if (found == nullptr || !found->is_number()) {
        return std::nullopt;
    }
    return found->get<double>();
}

std::string_view status_of(const Json& player) {
    const auto status = text(player, "PlaybackStatus");
    if (status == "Playing") {
        return "playing";
    }
    return status == "Paused" ? "paused" : "stopped";
}

std::optional<std::string_view> repeat_of(const Json& player) {
    const auto mode = text(player, "LoopStatus");
    if (mode == "None") {
        return "none";
    }
    if (mode == "Track") {
        return "track";
    }
    if (mode == "Playlist") {
        return "playlist";
    }
    return std::nullopt;
}

// `xesam:artist` is a list of strings, which a few players send as one.
std::optional<std::string> artists(const Json& metadata) {
    const auto* const found = member(metadata, "xesam:artist");
    if (found == nullptr) {
        return std::nullopt;
    }
    std::string joined;
    const auto add = [&](const Json& name) {
        if (name.is_string() && !name.get<std::string>().empty()) {
            joined += (joined.empty() ? "" : ", ") + name.get<std::string>();
        }
    };
    if (found->is_array()) {
        std::ranges::for_each(*found, add);
    } else {
        add(*found);
    }
    return joined.empty() ? std::nullopt : std::optional(joined);
}

Can can_of(const Json& root, const Json& player) {
    return {.play = flag(player, "CanPlay"),
            .pause = flag(player, "CanPause"),
            .next = flag(player, "CanGoNext"),
            .previous = flag(player, "CanGoPrevious"),
            .seek = flag(player, "CanSeek"),
            .raise = flag(root, "CanRaise")};
}

} // namespace

// Players send times as int64, and some as uint64 or a string of one.
std::optional<double> position_seconds(const Json& micros) {
    double value = 0.0;
    if (micros.is_number()) {
        value = micros.get<double>();
    } else if (micros.is_string()) {
        const auto& text = micros.get_ref<const std::string&>();
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (error != std::errc() || end != text.data() + text.size()) {
            return std::nullopt;
        }
    } else {
        return std::nullopt;
    }
    const auto seconds = value / 1e6;
    return std::isfinite(seconds) && seconds >= 0.0 ? std::optional(seconds) : std::nullopt;
}

std::string short_name(std::string_view id) {
    const auto rest = id.starts_with(kBusPrefix) ? id.substr(kBusPrefix.size()) : id;
    return std::string(rest.substr(0, rest.find(".instance")));
}

std::string_view loop_status(std::string_view repeat) {
    if (repeat == "track") {
        return "Track";
    }
    return repeat == "playlist" ? "Playlist" : "None";
}

Player player_of(std::string_view id, const Json& root, const Json& player) {
    const auto* const found = member(player, "Metadata");
    const Json metadata = found != nullptr ? *found : Json::object();
    Player result;
    result.id = std::string(id);
    result.name = text(root, "Identity").value_or(short_name(id));
    result.app_id = text(root, "DesktopEntry");
    result.status = status_of(player);
    result.title = text(metadata, "xesam:title");
    result.artist = artists(metadata);
    result.album = text(metadata, "xesam:album");
    result.art_url = text(metadata, "mpris:artUrl");
    if (const auto* const length = member(metadata, "mpris:length")) {
        if (const auto seconds = position_seconds(*length); seconds && *seconds > 0.0) {
            result.length = seconds;
        }
    }
    if (const auto volume = number(player, "Volume"); volume && std::isfinite(*volume)) {
        result.volume = std::round(std::max(*volume, 0.0) * 100.0);
    }
    if (const auto* const shuffle = member(player, "Shuffle");
        shuffle != nullptr && shuffle->is_boolean()) {
        result.shuffle = shuffle->get<bool>();
    }
    result.repeat = repeat_of(player);
    if (const auto rate = number(player, "Rate"); rate && std::isfinite(*rate) && *rate > 0.0) {
        result.rate = *rate;
    }
    result.can = can_of(root, player);
    return result;
}

} // namespace lunebar::services::media
