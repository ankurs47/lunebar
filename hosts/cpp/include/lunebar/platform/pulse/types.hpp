#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lunebar::platform::pulse {

/// One raw volume per channel, as libpulse counts them: `kNormalVolume` is 100%.
using Volumes = std::vector<std::uint32_t>;

inline constexpr std::uint32_t kNormalVolume = 0x10000U;
/// The loudest libpulse accepts (`PA_VOLUME_MAX`).
inline constexpr std::uint32_t kMaxVolume = UINT32_MAX / 2;
inline constexpr std::size_t kMaxChannels = 32;

enum class Availability : unsigned char { Unknown, No, Yes };

/// What a port is, where the server knows (`pa_device_port_type_t`).
enum class PortType : unsigned char {
    Unknown,
    Aux,
    Speaker,
    Headphones,
    Line,
    Mic,
    Headset,
    Handset,
    Earpiece,
    Spdif,
    Hdmi,
    Tv,
    Radio,
    Video,
    Usb,
    Bluetooth,
    Portable,
    Handsfree,
    Car,
    HiFi,
    Phone,
    Network,
    Analog,
};

struct Port {
    std::string name;
    std::string description;
    Availability available = Availability::Unknown;
    PortType type = PortType::Unknown;
};

/// The string properties of a device or stream (`node.nick`, `application.name`, ...).
using Props = std::map<std::string, std::string, std::less<>>;

/// A sink or a source.
struct Device {
    std::uint32_t index = 0;
    std::string name;
    std::string description;
    Props props;
    Volumes volume;
    bool mute = false;
    std::vector<Port> ports;
    std::optional<std::string> active_port;
    /// For a source, the sink it monitors.
    std::optional<std::uint32_t> monitor_of_sink;
};

/// An app's playback (a sink input) or recording (a source output) stream.
struct Stream {
    std::uint32_t index = 0;
    std::string name;
    Props props;
    Volumes volume;
    bool mute = false;
    /// The index of the sink or source it is on.
    std::uint32_t device = 0;
};

struct Server {
    std::optional<std::string> default_sink;
    std::optional<std::string> default_source;
};

enum class State : unsigned char { Connecting, Ready, Failed, Terminated };
enum class Facility : unsigned char { Server, Sink, Source, SinkInput, SourceOutput, Other };
enum class Operation : unsigned char { New, Changed, Removed };

/// What a change or a query is about: a sink or source by name, a stream by index.
enum class Object : unsigned char { Sink, Source, SinkInput, SourceOutput };

struct Item {
    Object object = Object::Sink;
    std::string name;
    std::uint32_t index = 0;
};

} // namespace lunebar::platform::pulse
