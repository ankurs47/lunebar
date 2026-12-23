#include "lunebar/services/audio/convert.hpp"

#include <algorithm>
#include <cmath>
#include <ranges>

namespace lunebar::services::audio {

namespace pulse = platform::pulse;

namespace {

std::optional<std::string> raw_property(const pulse::Props& props, std::string_view key) {
    const auto found = props.find(key);
    return found == props.end() ? std::nullopt : std::optional(found->second);
}

// A property that says something: an empty one is as good as none.
std::optional<std::string> property(const pulse::Props& props, std::string_view key) {
    auto value = raw_property(props, key);
    return value && !value->empty() ? value : std::nullopt;
}

// The app's desktop id where the stream says, else its icon or binary, for icon lookup.
std::optional<std::string> app_id_of(const pulse::Props& props) {
    for (const std::string_view key : {"pipewire.access.portal.app_id", "application.id",
                                       "application.icon_name", "application.process.binary"}) {
        if (auto value = property(props, key)) {
            return value;
        }
    }
    return std::nullopt;
}

Port port_of(const pulse::Port& port) {
    return {.id = port.name,
            .name = port.description.empty() ? port.name : port.description,
            .available = port.available != pulse::Availability::No,
            .kind = kind_name(port.type)};
}

} // namespace

Converted<Device> convert(const pulse::Device& device) {
    Device item;
    item.id = device.name;
    item.name = device.description.empty() ? device.name : device.description;
    item.short_name = property(device.props, "node.nick").value_or(item.name);
    item.icon = raw_property(device.props, "device.icon_name");
    item.form_factor = property(device.props, "device.form_factor");
    item.volume = percent_of(device.volume);
    item.muted = device.mute;
    item.ports = device.ports | std::views::transform(port_of) | std::ranges::to<std::vector>();
    item.port = device.active_port;
    item.plugged = plugged_by(device.ports);
    return {.item = std::move(item), .volumes = device.volume};
}

Converted<Stream> convert(const pulse::Stream& stream) {
    Stream item;
    item.id = stream.index;
    item.app = raw_property(stream.props, "application.name");
    item.app_id = app_id_of(stream.props);
    item.title = raw_property(stream.props, "media.name");
    if (!item.title && !stream.name.empty()) {
        item.title = stream.name;
    }
    item.volume = percent_of(stream.volume);
    item.muted = stream.mute;
    return {.item = std::move(item), .volumes = stream.volume};
}

pulse::Volumes scaled(const pulse::Volumes& volumes, double percent) {
    const auto target = std::clamp(std::round(percent / 100.0 * pulse::kNormalVolume), 0.0,
                                   static_cast<double>(pulse::kMaxVolume));
    const auto loudest = volumes.empty() ? 0U : *std::ranges::max_element(volumes);
    pulse::Volumes result = volumes;
    for (auto& volume : result) {
        // As `pa_cvolume_scale`: the loudest channel gets `target`, the others keep their ratio.
        volume = loudest == 0
                     ? static_cast<std::uint32_t>(target)
                     : static_cast<std::uint32_t>(std::min<std::uint64_t>(
                           std::uint64_t{volume} * static_cast<std::uint64_t>(target) / loudest,
                           pulse::kMaxVolume));
    }
    return result;
}

std::optional<double> percent_of(const pulse::Volumes& volumes) {
    const auto loudest = volumes.empty() ? 0U : *std::ranges::max_element(volumes);
    if (volumes.empty() || loudest > pulse::kMaxVolume) {
        return std::nullopt;
    }
    const double raw = static_cast<double>(loudest) / pulse::kNormalVolume * 100.0;
    // Two decimals: the server's steps are finer than anything shown.
    return std::round(raw * 100.0) / 100.0;
}

Plugged plugged_by(std::span<const pulse::Port> ports) {
    std::optional<Plugged> seen;
    for (const auto& port : ports) {
        if (seen == Plugged::Yes || port.available == pulse::Availability::Yes) {
            seen = Plugged::Yes;
        } else if (seen == Plugged::Unknown || port.available == pulse::Availability::Unknown) {
            seen = Plugged::Unknown;
        } else {
            seen = Plugged::No;
        }
    }
    return seen.value_or(Plugged::Yes);
}

std::optional<std::string> kind_name(pulse::PortType type) {
    using Type = pulse::PortType;
    using Name = std::pair<Type, std::string_view>;
    constexpr std::array<Name, 22> names = {{{Type::Aux, "aux"},
                                             {Type::Speaker, "speaker"},
                                             {Type::Headphones, "headphones"},
                                             {Type::Line, "line"},
                                             {Type::Mic, "mic"},
                                             {Type::Headset, "headset"},
                                             {Type::Handset, "handset"},
                                             {Type::Earpiece, "earpiece"},
                                             {Type::Spdif, "spdif"},
                                             {Type::Hdmi, "hdmi"},
                                             {Type::Tv, "tv"},
                                             {Type::Radio, "radio"},
                                             {Type::Video, "video"},
                                             {Type::Usb, "usb"},
                                             {Type::Bluetooth, "bluetooth"},
                                             {Type::Portable, "portable"},
                                             {Type::Handsfree, "handsfree"},
                                             {Type::Car, "car"},
                                             {Type::HiFi, "hifi"},
                                             {Type::Phone, "phone"},
                                             {Type::Network, "network"},
                                             {Type::Analog, "analog"}}};
    const auto* const found = std::ranges::find(names, type, &Name::first);
    return found == names.end() ? std::nullopt : std::optional(std::string(found->second));
}

} // namespace lunebar::services::audio
