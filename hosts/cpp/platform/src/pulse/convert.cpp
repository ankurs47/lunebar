#include "convert.hpp"

#include <algorithm>
#include <pulse/def.h>

namespace lunebar::platform::pulse {

static_assert(kNormalVolume == PA_VOLUME_NORM);
static_assert(kMaxVolume == PA_VOLUME_MAX);
static_assert(kMaxChannels == PA_CHANNELS_MAX);

namespace {

std::string text(const char* value) {
    return value != nullptr ? value : "";
}

std::optional<std::string> optional_text(const char* value) {
    return value != nullptr ? std::optional<std::string>(value) : std::nullopt;
}

Props props_of(pa_proplist* list) {
    Props props;
    void* state = nullptr;
    while (const char* const key = pa_proplist_iterate(list, &state)) {
        // A binary property has no text.
        if (const char* const value = pa_proplist_gets(list, key)) {
            props.emplace(key, value);
        }
    }
    return props;
}

Volumes volumes_of(const pa_cvolume& volume) {
    const auto channels = std::min<std::size_t>(volume.channels, kMaxChannels);
    return {volume.values, volume.values + channels};
}

Availability availability_of(int available) {
    switch (available) {
    case PA_PORT_AVAILABLE_NO:
        return Availability::No;
    case PA_PORT_AVAILABLE_YES:
        return Availability::Yes;
    default:
        return Availability::Unknown;
    }
}

PortType type_of(std::uint32_t type) {
    switch (type) {
    case PA_DEVICE_PORT_TYPE_AUX:
        return PortType::Aux;
    case PA_DEVICE_PORT_TYPE_SPEAKER:
        return PortType::Speaker;
    case PA_DEVICE_PORT_TYPE_HEADPHONES:
        return PortType::Headphones;
    case PA_DEVICE_PORT_TYPE_LINE:
        return PortType::Line;
    case PA_DEVICE_PORT_TYPE_MIC:
        return PortType::Mic;
    case PA_DEVICE_PORT_TYPE_HEADSET:
        return PortType::Headset;
    case PA_DEVICE_PORT_TYPE_HANDSET:
        return PortType::Handset;
    case PA_DEVICE_PORT_TYPE_EARPIECE:
        return PortType::Earpiece;
    case PA_DEVICE_PORT_TYPE_SPDIF:
        return PortType::Spdif;
    case PA_DEVICE_PORT_TYPE_HDMI:
        return PortType::Hdmi;
    case PA_DEVICE_PORT_TYPE_TV:
        return PortType::Tv;
    case PA_DEVICE_PORT_TYPE_RADIO:
        return PortType::Radio;
    case PA_DEVICE_PORT_TYPE_VIDEO:
        return PortType::Video;
    case PA_DEVICE_PORT_TYPE_USB:
        return PortType::Usb;
    case PA_DEVICE_PORT_TYPE_BLUETOOTH:
        return PortType::Bluetooth;
    case PA_DEVICE_PORT_TYPE_PORTABLE:
        return PortType::Portable;
    case PA_DEVICE_PORT_TYPE_HANDSFREE:
        return PortType::Handsfree;
    case PA_DEVICE_PORT_TYPE_CAR:
        return PortType::Car;
    case PA_DEVICE_PORT_TYPE_HIFI:
        return PortType::HiFi;
    case PA_DEVICE_PORT_TYPE_PHONE:
        return PortType::Phone;
    case PA_DEVICE_PORT_TYPE_NETWORK:
        return PortType::Network;
    case PA_DEVICE_PORT_TYPE_ANALOG:
        return PortType::Analog;
    default:
        return PortType::Unknown;
    }
}

template <typename PortInfo> std::vector<Port> ports_of(PortInfo** ports, std::uint32_t count) {
    std::vector<Port> found;
    found.reserve(count);
    for (std::uint32_t at = 0; ports != nullptr && at < count; ++at) {
        const auto& port = *ports[at];
        found.push_back({.name = text(port.name),
                         .description = text(port.description),
                         .available = availability_of(port.available),
                         .type = type_of(port.type)});
    }
    return found;
}

template <typename Info> Device device_from(const Info& info) {
    Device device;
    device.index = info.index;
    device.name = text(info.name);
    device.description = text(info.description);
    device.props = props_of(info.proplist);
    device.volume = volumes_of(info.volume);
    device.mute = info.mute != 0;
    device.ports = ports_of(info.ports, info.n_ports);
    if (info.active_port != nullptr) {
        device.active_port = optional_text(info.active_port->name);
    }
    return device;
}

template <typename Info> Stream stream_from(const Info& info, std::uint32_t device) {
    Stream stream;
    stream.index = info.index;
    stream.name = text(info.name);
    stream.props = props_of(info.proplist);
    stream.volume = volumes_of(info.volume);
    stream.mute = info.mute != 0;
    stream.device = device;
    return stream;
}

} // namespace

Device device_of(const pa_sink_info& info) {
    return device_from(info);
}

Device device_of(const pa_source_info& info) {
    auto device = device_from(info);
    if (info.monitor_of_sink != PA_INVALID_INDEX) {
        device.monitor_of_sink = info.monitor_of_sink;
    }
    return device;
}

Stream stream_of(const pa_sink_input_info& info) {
    return stream_from(info, info.sink);
}

Stream stream_of(const pa_source_output_info& info) {
    return stream_from(info, info.source);
}

Server server_of(const pa_server_info& info) {
    return {.default_sink = optional_text(info.default_sink_name),
            .default_source = optional_text(info.default_source_name)};
}

pa_cvolume cvolume_of(const Volumes& volume) {
    pa_cvolume result;
    pa_cvolume_init(&result);
    if (volume.empty() || volume.size() > kMaxChannels) {
        return result;
    }
    result.channels = static_cast<std::uint8_t>(volume.size());
    std::ranges::copy(volume, static_cast<std::uint32_t*>(result.values));
    return result;
}

} // namespace lunebar::platform::pulse
