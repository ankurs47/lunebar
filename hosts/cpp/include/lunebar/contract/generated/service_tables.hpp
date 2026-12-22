// Generated from contract/services.json by tools/schema/services.py. Do not edit by hand.
#pragma once

#include "lunebar/contract/convert.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace lunebar::contract::services {

using ::lunebar::contract::from_value;
using ::lunebar::contract::to_value;

inline constexpr std::string_view kContractVersion = "0.1.0";

enum class BatteryState : std::uint8_t {
    Charging,
    Discharging,
    Full,
    NotCharging,
    Empty,
    Unknown,
};

[[nodiscard]] constexpr std::string_view to_string(BatteryState v) noexcept {
    switch (v) {
    case BatteryState::Charging:
        return "charging";
    case BatteryState::Discharging:
        return "discharging";
    case BatteryState::Full:
        return "full";
    case BatteryState::NotCharging:
        return "not_charging";
    case BatteryState::Empty:
        return "empty";
    case BatteryState::Unknown:
        return "unknown";
    }
    std::unreachable();
}

[[nodiscard]] inline Value to_value(BatteryState v) {
    return Value(to_string(v));
}

[[nodiscard]] inline BatteryState from_value(const Value& v, std::type_identity<BatteryState>, std::string_view ctx) {
    auto s = v.as_str();
    if (!s.has_value()) {
        fail_host(HostErrorKind::Invalid, "{}: expected a string, got {}", ctx, v.kind());
    }
    if (*s == "charging") {
        return BatteryState::Charging;
    }
    if (*s == "discharging") {
        return BatteryState::Discharging;
    }
    if (*s == "full") {
        return BatteryState::Full;
    }
    if (*s == "not_charging") {
        return BatteryState::NotCharging;
    }
    if (*s == "empty") {
        return BatteryState::Empty;
    }
    if (*s == "unknown") {
        return BatteryState::Unknown;
    }
    fail_host(HostErrorKind::Invalid, "{}: invalid BatteryState value {}", ctx, *s);
}

enum class SensorKind : std::uint8_t {
    Temperature,
    Fan,
    Voltage,
    Current,
    Power,
};

[[nodiscard]] constexpr std::string_view to_string(SensorKind v) noexcept {
    switch (v) {
    case SensorKind::Temperature:
        return "temperature";
    case SensorKind::Fan:
        return "fan";
    case SensorKind::Voltage:
        return "voltage";
    case SensorKind::Current:
        return "current";
    case SensorKind::Power:
        return "power";
    }
    std::unreachable();
}

[[nodiscard]] inline Value to_value(SensorKind v) {
    return Value(to_string(v));
}

[[nodiscard]] inline SensorKind from_value(const Value& v, std::type_identity<SensorKind>, std::string_view ctx) {
    auto s = v.as_str();
    if (!s.has_value()) {
        fail_host(HostErrorKind::Invalid, "{}: expected a string, got {}", ctx, v.kind());
    }
    if (*s == "temperature") {
        return SensorKind::Temperature;
    }
    if (*s == "fan") {
        return SensorKind::Fan;
    }
    if (*s == "voltage") {
        return SensorKind::Voltage;
    }
    if (*s == "current") {
        return SensorKind::Current;
    }
    if (*s == "power") {
        return SensorKind::Power;
    }
    fail_host(HostErrorKind::Invalid, "{}: invalid SensorKind value {}", ctx, *s);
}

enum class LinkKind : std::uint8_t {
    Wifi,
    Ethernet,
    Vpn,
    Other,
};

[[nodiscard]] constexpr std::string_view to_string(LinkKind v) noexcept {
    switch (v) {
    case LinkKind::Wifi:
        return "wifi";
    case LinkKind::Ethernet:
        return "ethernet";
    case LinkKind::Vpn:
        return "vpn";
    case LinkKind::Other:
        return "other";
    }
    std::unreachable();
}

[[nodiscard]] inline Value to_value(LinkKind v) {
    return Value(to_string(v));
}

[[nodiscard]] inline LinkKind from_value(const Value& v, std::type_identity<LinkKind>, std::string_view ctx) {
    auto s = v.as_str();
    if (!s.has_value()) {
        fail_host(HostErrorKind::Invalid, "{}: expected a string, got {}", ctx, v.kind());
    }
    if (*s == "wifi") {
        return LinkKind::Wifi;
    }
    if (*s == "ethernet") {
        return LinkKind::Ethernet;
    }
    if (*s == "vpn") {
        return LinkKind::Vpn;
    }
    if (*s == "other") {
        return LinkKind::Other;
    }
    fail_host(HostErrorKind::Invalid, "{}: invalid LinkKind value {}", ctx, *s);
}

struct AudioPort {
    std::string id;
    std::string name;
    bool available{};
    std::optional<std::string> kind;

    [[nodiscard]] bool operator==(const AudioPort&) const = default;
};

struct TrayMenuEntry {
    double id{};
    std::string label;
    std::optional<std::string> icon;
    bool enabled{};
    bool separator{};
    std::optional<std::string> toggle;
    bool checked{};
    bool submenu{};
    std::vector<TrayMenuEntry> children;

    [[nodiscard]] bool operator==(const TrayMenuEntry&) const = default;
};

struct MediaCan {
    bool play{};
    bool pause{};
    bool next{};
    bool previous{};
    bool seek{};
    bool raise{};

    [[nodiscard]] bool operator==(const MediaCan&) const = default;
};

struct Workspace {
    std::string id;
    double index{};
    std::optional<std::string> name;
    std::optional<std::string> output;
    bool active{};
    bool focused{};
    bool urgent{};

    [[nodiscard]] bool operator==(const Workspace&) const = default;
};

struct Window {
    std::string id;
    std::string title;
    std::string app_id;
    std::optional<std::string> workspace;
    std::optional<std::string> output;
    bool focused{};
    bool urgent{};
    bool floating{};
    bool fullscreen{};
    std::optional<double> column;

    [[nodiscard]] bool operator==(const Window&) const = default;
};

struct AudioDevice {
    std::string id;
    std::string name;
    std::optional<std::string> short_name;
    std::optional<std::string> icon;
    std::optional<std::string> form_factor;
    std::optional<double> volume;
    bool muted{};
    bool default_{};
    std::vector<AudioPort> ports;
    std::optional<std::string> port;

    [[nodiscard]] bool operator==(const AudioDevice&) const = default;
};

struct AudioStream {
    double id{};
    std::optional<std::string> app;
    std::optional<std::string> app_id;
    std::optional<std::string> title;
    std::optional<double> volume;
    bool muted{};
    std::optional<std::string> device;

    [[nodiscard]] bool operator==(const AudioStream&) const = default;
};

struct Battery {
    std::string id;
    std::optional<std::string> name;
    std::string kind;
    std::optional<double> percent;
    BatteryState state;
    std::optional<std::string> icon;

    [[nodiscard]] bool operator==(const Battery&) const = default;
};

struct BluetoothDevice {
    std::string id;
    std::string name;
    std::optional<std::string> icon;
    bool paired{};
    bool trusted{};
    bool connected{};
    bool busy{};
    std::optional<double> battery;

    [[nodiscard]] bool operator==(const BluetoothDevice&) const = default;
};

struct BrightnessDisplay {
    std::string id;
    std::string name;
    std::string kind;
    std::optional<double> level;
    std::optional<std::string> output;

    [[nodiscard]] bool operator==(const BrightnessDisplay&) const = default;
};

struct MediaPlayer {
    std::string id;
    std::string name;
    std::optional<std::string> app_id;
    std::string status;
    std::optional<std::string> title;
    std::optional<std::string> artist;
    std::optional<std::string> album;
    std::optional<std::string> art_url;
    std::optional<double> length;
    std::optional<double> volume;
    std::optional<bool> shuffle;
    std::optional<std::string> repeat;
    double rate{};
    MediaCan can;

    [[nodiscard]] bool operator==(const MediaPlayer&) const = default;
};

struct NetworkLink {
    std::string id;
    LinkKind kind;
    std::string name;
    std::optional<std::string> device;
    std::optional<double> strength;
    std::vector<std::string> addresses;
    std::optional<std::string> gateway;
    std::vector<std::string> dns;
    std::optional<std::string> hw_address;

    [[nodiscard]] bool operator==(const NetworkLink&) const = default;
};

struct WifiNetwork {
    std::string id;
    std::string ssid;
    std::optional<double> strength;
    std::string security;
    std::optional<std::string> band;
    bool active{};
    bool known{};

    [[nodiscard]] bool operator==(const WifiNetwork&) const = default;
};

struct NetworkProfile {
    std::string id;
    std::string name;
    LinkKind kind;
    bool active{};

    [[nodiscard]] bool operator==(const NetworkProfile&) const = default;
};

struct SensorReading {
    std::string id;
    std::string chip;
    std::string label;
    SensorKind kind;
    double value{};
    std::optional<double> high;
    std::optional<double> critical;

    [[nodiscard]] bool operator==(const SensorReading&) const = default;
};

struct SystemMemory {
    std::optional<double> total;
    std::optional<double> used;
    std::optional<double> available;
    std::optional<double> cached;
    std::optional<double> percent;

    [[nodiscard]] bool operator==(const SystemMemory&) const = default;
};

struct SystemSwap {
    std::optional<double> total;
    std::optional<double> used;
    std::optional<double> percent;

    [[nodiscard]] bool operator==(const SystemSwap&) const = default;
};

struct SystemCore {
    std::string id;
    std::optional<double> usage;
    std::optional<double> frequency;

    [[nodiscard]] bool operator==(const SystemCore&) const = default;
};

struct SystemDisk {
    std::string id;
    std::string mount;
    std::string device;
    std::string fs;
    double total{};
    double used{};
    double available{};
    std::optional<double> percent;

    [[nodiscard]] bool operator==(const SystemDisk&) const = default;
};

struct SystemProcess {
    double id{};
    std::string name;
    double cpu{};
    double memory{};
    std::optional<double> memory_percent;

    [[nodiscard]] bool operator==(const SystemProcess&) const = default;
};

struct TrayItem {
    std::string id;
    std::optional<std::string> sni_id;
    std::optional<std::string> title;
    std::optional<std::string> icon;
    std::string status;
    std::optional<std::string> tooltip;
    bool has_menu{};
    bool menu_only{};

    [[nodiscard]] bool operator==(const TrayItem&) const = default;
};

[[nodiscard]] inline Value to_value(const AudioPort& v);
[[nodiscard]] inline AudioPort from_value(const Value& v, std::type_identity<AudioPort>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const TrayMenuEntry& v);
[[nodiscard]] inline TrayMenuEntry from_value(const Value& v, std::type_identity<TrayMenuEntry>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const MediaCan& v);
[[nodiscard]] inline MediaCan from_value(const Value& v, std::type_identity<MediaCan>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const Workspace& v);
[[nodiscard]] inline Workspace from_value(const Value& v, std::type_identity<Workspace>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const Window& v);
[[nodiscard]] inline Window from_value(const Value& v, std::type_identity<Window>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const AudioDevice& v);
[[nodiscard]] inline AudioDevice from_value(const Value& v, std::type_identity<AudioDevice>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const AudioStream& v);
[[nodiscard]] inline AudioStream from_value(const Value& v, std::type_identity<AudioStream>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const Battery& v);
[[nodiscard]] inline Battery from_value(const Value& v, std::type_identity<Battery>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const BluetoothDevice& v);
[[nodiscard]] inline BluetoothDevice from_value(const Value& v, std::type_identity<BluetoothDevice>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const BrightnessDisplay& v);
[[nodiscard]] inline BrightnessDisplay from_value(const Value& v, std::type_identity<BrightnessDisplay>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const MediaPlayer& v);
[[nodiscard]] inline MediaPlayer from_value(const Value& v, std::type_identity<MediaPlayer>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const NetworkLink& v);
[[nodiscard]] inline NetworkLink from_value(const Value& v, std::type_identity<NetworkLink>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const WifiNetwork& v);
[[nodiscard]] inline WifiNetwork from_value(const Value& v, std::type_identity<WifiNetwork>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const NetworkProfile& v);
[[nodiscard]] inline NetworkProfile from_value(const Value& v, std::type_identity<NetworkProfile>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const SensorReading& v);
[[nodiscard]] inline SensorReading from_value(const Value& v, std::type_identity<SensorReading>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const SystemMemory& v);
[[nodiscard]] inline SystemMemory from_value(const Value& v, std::type_identity<SystemMemory>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const SystemSwap& v);
[[nodiscard]] inline SystemSwap from_value(const Value& v, std::type_identity<SystemSwap>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const SystemCore& v);
[[nodiscard]] inline SystemCore from_value(const Value& v, std::type_identity<SystemCore>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const SystemDisk& v);
[[nodiscard]] inline SystemDisk from_value(const Value& v, std::type_identity<SystemDisk>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const SystemProcess& v);
[[nodiscard]] inline SystemProcess from_value(const Value& v, std::type_identity<SystemProcess>, std::string_view ctx);
[[nodiscard]] inline Value to_value(const TrayItem& v);
[[nodiscard]] inline TrayItem from_value(const Value& v, std::type_identity<TrayItem>, std::string_view ctx);

[[nodiscard]] inline Value to_value(const AudioPort& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"name", to_value(v.name)},
        {"available", to_value(v.available)},
        {"kind", to_value(v.kind)},
    });
}

[[nodiscard]] inline AudioPort from_value(const Value& v, std::type_identity<AudioPort>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return AudioPort{
        .id = from_value_as<std::string>(v.get("id"), "AudioPort.id"),
        .name = from_value_as<std::string>(v.get("name"), "AudioPort.name"),
        .available = from_value_as<bool>(v.get("available"), "AudioPort.available"),
        .kind = from_value_as<std::optional<std::string>>(v.get("kind"), "AudioPort.kind"),
    };
}

[[nodiscard]] inline Value to_value(const TrayMenuEntry& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"label", to_value(v.label)},
        {"icon", to_value(v.icon)},
        {"enabled", to_value(v.enabled)},
        {"separator", to_value(v.separator)},
        {"toggle", to_value(v.toggle)},
        {"checked", to_value(v.checked)},
        {"submenu", to_value(v.submenu)},
        {"children", to_value(v.children)},
    });
}

[[nodiscard]] inline TrayMenuEntry from_value(const Value& v, std::type_identity<TrayMenuEntry>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return TrayMenuEntry{
        .id = from_value_as<double>(v.get("id"), "TrayMenuEntry.id"),
        .label = from_value_as<std::string>(v.get("label"), "TrayMenuEntry.label"),
        .icon = from_value_as<std::optional<std::string>>(v.get("icon"), "TrayMenuEntry.icon"),
        .enabled = from_value_as<bool>(v.get("enabled"), "TrayMenuEntry.enabled"),
        .separator = from_value_as<bool>(v.get("separator"), "TrayMenuEntry.separator"),
        .toggle = from_value_as<std::optional<std::string>>(v.get("toggle"), "TrayMenuEntry.toggle"),
        .checked = from_value_as<bool>(v.get("checked"), "TrayMenuEntry.checked"),
        .submenu = from_value_as<bool>(v.get("submenu"), "TrayMenuEntry.submenu"),
        .children = from_value_as<std::vector<TrayMenuEntry>>(v.get("children"), "TrayMenuEntry.children"),
    };
}

[[nodiscard]] inline Value to_value(const MediaCan& v) {
    return Value::object({
        {"play", to_value(v.play)},
        {"pause", to_value(v.pause)},
        {"next", to_value(v.next)},
        {"previous", to_value(v.previous)},
        {"seek", to_value(v.seek)},
        {"raise", to_value(v.raise)},
    });
}

[[nodiscard]] inline MediaCan from_value(const Value& v, std::type_identity<MediaCan>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return MediaCan{
        .play = from_value_as<bool>(v.get("play"), "MediaCan.play"),
        .pause = from_value_as<bool>(v.get("pause"), "MediaCan.pause"),
        .next = from_value_as<bool>(v.get("next"), "MediaCan.next"),
        .previous = from_value_as<bool>(v.get("previous"), "MediaCan.previous"),
        .seek = from_value_as<bool>(v.get("seek"), "MediaCan.seek"),
        .raise = from_value_as<bool>(v.get("raise"), "MediaCan.raise"),
    };
}

[[nodiscard]] inline Value to_value(const Workspace& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"index", to_value(v.index)},
        {"name", to_value(v.name)},
        {"output", to_value(v.output)},
        {"active", to_value(v.active)},
        {"focused", to_value(v.focused)},
        {"urgent", to_value(v.urgent)},
    });
}

[[nodiscard]] inline Workspace from_value(const Value& v, std::type_identity<Workspace>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return Workspace{
        .id = from_value_as<std::string>(v.get("id"), "Workspace.id"),
        .index = from_value_as<double>(v.get("index"), "Workspace.index"),
        .name = from_value_as<std::optional<std::string>>(v.get("name"), "Workspace.name"),
        .output = from_value_as<std::optional<std::string>>(v.get("output"), "Workspace.output"),
        .active = from_value_as<bool>(v.get("active"), "Workspace.active"),
        .focused = from_value_as<bool>(v.get("focused"), "Workspace.focused"),
        .urgent = from_value_as<bool>(v.get("urgent"), "Workspace.urgent"),
    };
}

[[nodiscard]] inline Value to_value(const Window& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"title", to_value(v.title)},
        {"app_id", to_value(v.app_id)},
        {"workspace", to_value(v.workspace)},
        {"output", to_value(v.output)},
        {"focused", to_value(v.focused)},
        {"urgent", to_value(v.urgent)},
        {"floating", to_value(v.floating)},
        {"fullscreen", to_value(v.fullscreen)},
        {"column", to_value(v.column)},
    });
}

[[nodiscard]] inline Window from_value(const Value& v, std::type_identity<Window>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return Window{
        .id = from_value_as<std::string>(v.get("id"), "Window.id"),
        .title = from_value_as<std::string>(v.get("title"), "Window.title"),
        .app_id = from_value_as<std::string>(v.get("app_id"), "Window.app_id"),
        .workspace = from_value_as<std::optional<std::string>>(v.get("workspace"), "Window.workspace"),
        .output = from_value_as<std::optional<std::string>>(v.get("output"), "Window.output"),
        .focused = from_value_as<bool>(v.get("focused"), "Window.focused"),
        .urgent = from_value_as<bool>(v.get("urgent"), "Window.urgent"),
        .floating = from_value_as<bool>(v.get("floating"), "Window.floating"),
        .fullscreen = from_value_as<bool>(v.get("fullscreen"), "Window.fullscreen"),
        .column = from_value_as<std::optional<double>>(v.get("column"), "Window.column"),
    };
}

[[nodiscard]] inline Value to_value(const AudioDevice& v) {
    ValueObject out;
    out.reserve(10);
    out.emplace_back("id", to_value(v.id));
    out.emplace_back("name", to_value(v.name));
    if (v.short_name.has_value()) {
        out.emplace_back("short_name", to_value(*v.short_name));
    }
    out.emplace_back("icon", to_value(v.icon));
    if (v.form_factor.has_value()) {
        out.emplace_back("form_factor", to_value(*v.form_factor));
    }
    out.emplace_back("volume", to_value(v.volume));
    out.emplace_back("muted", to_value(v.muted));
    out.emplace_back("default", to_value(v.default_));
    out.emplace_back("ports", to_value(v.ports));
    out.emplace_back("port", to_value(v.port));
    return Value::object(std::move(out));
}

[[nodiscard]] inline AudioDevice from_value(const Value& v, std::type_identity<AudioDevice>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return AudioDevice{
        .id = from_value_as<std::string>(v.get("id"), "AudioDevice.id"),
        .name = from_value_as<std::string>(v.get("name"), "AudioDevice.name"),
        .short_name = from_value_as<std::optional<std::string>>(v.get("short_name"), "AudioDevice.short_name"),
        .icon = from_value_as<std::optional<std::string>>(v.get("icon"), "AudioDevice.icon"),
        .form_factor = from_value_as<std::optional<std::string>>(v.get("form_factor"), "AudioDevice.form_factor"),
        .volume = from_value_as<std::optional<double>>(v.get("volume"), "AudioDevice.volume"),
        .muted = from_value_as<bool>(v.get("muted"), "AudioDevice.muted"),
        .default_ = from_value_as<bool>(v.get("default"), "AudioDevice.default"),
        .ports = from_value_as<std::vector<AudioPort>>(v.get("ports"), "AudioDevice.ports"),
        .port = from_value_as<std::optional<std::string>>(v.get("port"), "AudioDevice.port"),
    };
}

[[nodiscard]] inline Value to_value(const AudioStream& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"app", to_value(v.app)},
        {"app_id", to_value(v.app_id)},
        {"title", to_value(v.title)},
        {"volume", to_value(v.volume)},
        {"muted", to_value(v.muted)},
        {"device", to_value(v.device)},
    });
}

[[nodiscard]] inline AudioStream from_value(const Value& v, std::type_identity<AudioStream>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return AudioStream{
        .id = from_value_as<double>(v.get("id"), "AudioStream.id"),
        .app = from_value_as<std::optional<std::string>>(v.get("app"), "AudioStream.app"),
        .app_id = from_value_as<std::optional<std::string>>(v.get("app_id"), "AudioStream.app_id"),
        .title = from_value_as<std::optional<std::string>>(v.get("title"), "AudioStream.title"),
        .volume = from_value_as<std::optional<double>>(v.get("volume"), "AudioStream.volume"),
        .muted = from_value_as<bool>(v.get("muted"), "AudioStream.muted"),
        .device = from_value_as<std::optional<std::string>>(v.get("device"), "AudioStream.device"),
    };
}

[[nodiscard]] inline Value to_value(const Battery& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"name", to_value(v.name)},
        {"kind", to_value(v.kind)},
        {"percent", to_value(v.percent)},
        {"state", to_value(v.state)},
        {"icon", to_value(v.icon)},
    });
}

[[nodiscard]] inline Battery from_value(const Value& v, std::type_identity<Battery>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return Battery{
        .id = from_value_as<std::string>(v.get("id"), "Battery.id"),
        .name = from_value_as<std::optional<std::string>>(v.get("name"), "Battery.name"),
        .kind = from_value_as<std::string>(v.get("kind"), "Battery.kind"),
        .percent = from_value_as<std::optional<double>>(v.get("percent"), "Battery.percent"),
        .state = from_value_as<BatteryState>(v.get("state"), "Battery.state"),
        .icon = from_value_as<std::optional<std::string>>(v.get("icon"), "Battery.icon"),
    };
}

[[nodiscard]] inline Value to_value(const BluetoothDevice& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"name", to_value(v.name)},
        {"icon", to_value(v.icon)},
        {"paired", to_value(v.paired)},
        {"trusted", to_value(v.trusted)},
        {"connected", to_value(v.connected)},
        {"busy", to_value(v.busy)},
        {"battery", to_value(v.battery)},
    });
}

[[nodiscard]] inline BluetoothDevice from_value(const Value& v, std::type_identity<BluetoothDevice>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return BluetoothDevice{
        .id = from_value_as<std::string>(v.get("id"), "BluetoothDevice.id"),
        .name = from_value_as<std::string>(v.get("name"), "BluetoothDevice.name"),
        .icon = from_value_as<std::optional<std::string>>(v.get("icon"), "BluetoothDevice.icon"),
        .paired = from_value_as<bool>(v.get("paired"), "BluetoothDevice.paired"),
        .trusted = from_value_as<bool>(v.get("trusted"), "BluetoothDevice.trusted"),
        .connected = from_value_as<bool>(v.get("connected"), "BluetoothDevice.connected"),
        .busy = from_value_as<bool>(v.get("busy"), "BluetoothDevice.busy"),
        .battery = from_value_as<std::optional<double>>(v.get("battery"), "BluetoothDevice.battery"),
    };
}

[[nodiscard]] inline Value to_value(const BrightnessDisplay& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"name", to_value(v.name)},
        {"kind", to_value(v.kind)},
        {"level", to_value(v.level)},
        {"output", to_value(v.output)},
    });
}

[[nodiscard]] inline BrightnessDisplay from_value(const Value& v, std::type_identity<BrightnessDisplay>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return BrightnessDisplay{
        .id = from_value_as<std::string>(v.get("id"), "BrightnessDisplay.id"),
        .name = from_value_as<std::string>(v.get("name"), "BrightnessDisplay.name"),
        .kind = from_value_as<std::string>(v.get("kind"), "BrightnessDisplay.kind"),
        .level = from_value_as<std::optional<double>>(v.get("level"), "BrightnessDisplay.level"),
        .output = from_value_as<std::optional<std::string>>(v.get("output"), "BrightnessDisplay.output"),
    };
}

[[nodiscard]] inline Value to_value(const MediaPlayer& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"name", to_value(v.name)},
        {"app_id", to_value(v.app_id)},
        {"status", to_value(v.status)},
        {"title", to_value(v.title)},
        {"artist", to_value(v.artist)},
        {"album", to_value(v.album)},
        {"art_url", to_value(v.art_url)},
        {"length", to_value(v.length)},
        {"volume", to_value(v.volume)},
        {"shuffle", to_value(v.shuffle)},
        {"repeat", to_value(v.repeat)},
        {"rate", to_value(v.rate)},
        {"can", to_value(v.can)},
    });
}

[[nodiscard]] inline MediaPlayer from_value(const Value& v, std::type_identity<MediaPlayer>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return MediaPlayer{
        .id = from_value_as<std::string>(v.get("id"), "MediaPlayer.id"),
        .name = from_value_as<std::string>(v.get("name"), "MediaPlayer.name"),
        .app_id = from_value_as<std::optional<std::string>>(v.get("app_id"), "MediaPlayer.app_id"),
        .status = from_value_as<std::string>(v.get("status"), "MediaPlayer.status"),
        .title = from_value_as<std::optional<std::string>>(v.get("title"), "MediaPlayer.title"),
        .artist = from_value_as<std::optional<std::string>>(v.get("artist"), "MediaPlayer.artist"),
        .album = from_value_as<std::optional<std::string>>(v.get("album"), "MediaPlayer.album"),
        .art_url = from_value_as<std::optional<std::string>>(v.get("art_url"), "MediaPlayer.art_url"),
        .length = from_value_as<std::optional<double>>(v.get("length"), "MediaPlayer.length"),
        .volume = from_value_as<std::optional<double>>(v.get("volume"), "MediaPlayer.volume"),
        .shuffle = from_value_as<std::optional<bool>>(v.get("shuffle"), "MediaPlayer.shuffle"),
        .repeat = from_value_as<std::optional<std::string>>(v.get("repeat"), "MediaPlayer.repeat"),
        .rate = from_value_as<double>(v.get("rate"), "MediaPlayer.rate"),
        .can = from_value_as<MediaCan>(v.get("can"), "MediaPlayer.can"),
    };
}

[[nodiscard]] inline Value to_value(const NetworkLink& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"kind", to_value(v.kind)},
        {"name", to_value(v.name)},
        {"device", to_value(v.device)},
        {"strength", to_value(v.strength)},
        {"addresses", to_value(v.addresses)},
        {"gateway", to_value(v.gateway)},
        {"dns", to_value(v.dns)},
        {"hw_address", to_value(v.hw_address)},
    });
}

[[nodiscard]] inline NetworkLink from_value(const Value& v, std::type_identity<NetworkLink>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return NetworkLink{
        .id = from_value_as<std::string>(v.get("id"), "NetworkLink.id"),
        .kind = from_value_as<LinkKind>(v.get("kind"), "NetworkLink.kind"),
        .name = from_value_as<std::string>(v.get("name"), "NetworkLink.name"),
        .device = from_value_as<std::optional<std::string>>(v.get("device"), "NetworkLink.device"),
        .strength = from_value_as<std::optional<double>>(v.get("strength"), "NetworkLink.strength"),
        .addresses = from_value_as<std::vector<std::string>>(v.get("addresses"), "NetworkLink.addresses"),
        .gateway = from_value_as<std::optional<std::string>>(v.get("gateway"), "NetworkLink.gateway"),
        .dns = from_value_as<std::vector<std::string>>(v.get("dns"), "NetworkLink.dns"),
        .hw_address = from_value_as<std::optional<std::string>>(v.get("hw_address"), "NetworkLink.hw_address"),
    };
}

[[nodiscard]] inline Value to_value(const WifiNetwork& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"ssid", to_value(v.ssid)},
        {"strength", to_value(v.strength)},
        {"security", to_value(v.security)},
        {"band", to_value(v.band)},
        {"active", to_value(v.active)},
        {"known", to_value(v.known)},
    });
}

[[nodiscard]] inline WifiNetwork from_value(const Value& v, std::type_identity<WifiNetwork>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return WifiNetwork{
        .id = from_value_as<std::string>(v.get("id"), "WifiNetwork.id"),
        .ssid = from_value_as<std::string>(v.get("ssid"), "WifiNetwork.ssid"),
        .strength = from_value_as<std::optional<double>>(v.get("strength"), "WifiNetwork.strength"),
        .security = from_value_as<std::string>(v.get("security"), "WifiNetwork.security"),
        .band = from_value_as<std::optional<std::string>>(v.get("band"), "WifiNetwork.band"),
        .active = from_value_as<bool>(v.get("active"), "WifiNetwork.active"),
        .known = from_value_as<bool>(v.get("known"), "WifiNetwork.known"),
    };
}

[[nodiscard]] inline Value to_value(const NetworkProfile& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"name", to_value(v.name)},
        {"kind", to_value(v.kind)},
        {"active", to_value(v.active)},
    });
}

[[nodiscard]] inline NetworkProfile from_value(const Value& v, std::type_identity<NetworkProfile>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return NetworkProfile{
        .id = from_value_as<std::string>(v.get("id"), "NetworkProfile.id"),
        .name = from_value_as<std::string>(v.get("name"), "NetworkProfile.name"),
        .kind = from_value_as<LinkKind>(v.get("kind"), "NetworkProfile.kind"),
        .active = from_value_as<bool>(v.get("active"), "NetworkProfile.active"),
    };
}

[[nodiscard]] inline Value to_value(const SensorReading& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"chip", to_value(v.chip)},
        {"label", to_value(v.label)},
        {"kind", to_value(v.kind)},
        {"value", to_value(v.value)},
        {"high", to_value(v.high)},
        {"critical", to_value(v.critical)},
    });
}

[[nodiscard]] inline SensorReading from_value(const Value& v, std::type_identity<SensorReading>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return SensorReading{
        .id = from_value_as<std::string>(v.get("id"), "SensorReading.id"),
        .chip = from_value_as<std::string>(v.get("chip"), "SensorReading.chip"),
        .label = from_value_as<std::string>(v.get("label"), "SensorReading.label"),
        .kind = from_value_as<SensorKind>(v.get("kind"), "SensorReading.kind"),
        .value = from_value_as<double>(v.get("value"), "SensorReading.value"),
        .high = from_value_as<std::optional<double>>(v.get("high"), "SensorReading.high"),
        .critical = from_value_as<std::optional<double>>(v.get("critical"), "SensorReading.critical"),
    };
}

[[nodiscard]] inline Value to_value(const SystemMemory& v) {
    return Value::object({
        {"total", to_value(v.total)},
        {"used", to_value(v.used)},
        {"available", to_value(v.available)},
        {"cached", to_value(v.cached)},
        {"percent", to_value(v.percent)},
    });
}

[[nodiscard]] inline SystemMemory from_value(const Value& v, std::type_identity<SystemMemory>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return SystemMemory{
        .total = from_value_as<std::optional<double>>(v.get("total"), "SystemMemory.total"),
        .used = from_value_as<std::optional<double>>(v.get("used"), "SystemMemory.used"),
        .available = from_value_as<std::optional<double>>(v.get("available"), "SystemMemory.available"),
        .cached = from_value_as<std::optional<double>>(v.get("cached"), "SystemMemory.cached"),
        .percent = from_value_as<std::optional<double>>(v.get("percent"), "SystemMemory.percent"),
    };
}

[[nodiscard]] inline Value to_value(const SystemSwap& v) {
    return Value::object({
        {"total", to_value(v.total)},
        {"used", to_value(v.used)},
        {"percent", to_value(v.percent)},
    });
}

[[nodiscard]] inline SystemSwap from_value(const Value& v, std::type_identity<SystemSwap>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return SystemSwap{
        .total = from_value_as<std::optional<double>>(v.get("total"), "SystemSwap.total"),
        .used = from_value_as<std::optional<double>>(v.get("used"), "SystemSwap.used"),
        .percent = from_value_as<std::optional<double>>(v.get("percent"), "SystemSwap.percent"),
    };
}

[[nodiscard]] inline Value to_value(const SystemCore& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"usage", to_value(v.usage)},
        {"frequency", to_value(v.frequency)},
    });
}

[[nodiscard]] inline SystemCore from_value(const Value& v, std::type_identity<SystemCore>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return SystemCore{
        .id = from_value_as<std::string>(v.get("id"), "SystemCore.id"),
        .usage = from_value_as<std::optional<double>>(v.get("usage"), "SystemCore.usage"),
        .frequency = from_value_as<std::optional<double>>(v.get("frequency"), "SystemCore.frequency"),
    };
}

[[nodiscard]] inline Value to_value(const SystemDisk& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"mount", to_value(v.mount)},
        {"device", to_value(v.device)},
        {"fs", to_value(v.fs)},
        {"total", to_value(v.total)},
        {"used", to_value(v.used)},
        {"available", to_value(v.available)},
        {"percent", to_value(v.percent)},
    });
}

[[nodiscard]] inline SystemDisk from_value(const Value& v, std::type_identity<SystemDisk>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return SystemDisk{
        .id = from_value_as<std::string>(v.get("id"), "SystemDisk.id"),
        .mount = from_value_as<std::string>(v.get("mount"), "SystemDisk.mount"),
        .device = from_value_as<std::string>(v.get("device"), "SystemDisk.device"),
        .fs = from_value_as<std::string>(v.get("fs"), "SystemDisk.fs"),
        .total = from_value_as<double>(v.get("total"), "SystemDisk.total"),
        .used = from_value_as<double>(v.get("used"), "SystemDisk.used"),
        .available = from_value_as<double>(v.get("available"), "SystemDisk.available"),
        .percent = from_value_as<std::optional<double>>(v.get("percent"), "SystemDisk.percent"),
    };
}

[[nodiscard]] inline Value to_value(const SystemProcess& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"name", to_value(v.name)},
        {"cpu", to_value(v.cpu)},
        {"memory", to_value(v.memory)},
        {"memory_percent", to_value(v.memory_percent)},
    });
}

[[nodiscard]] inline SystemProcess from_value(const Value& v, std::type_identity<SystemProcess>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return SystemProcess{
        .id = from_value_as<double>(v.get("id"), "SystemProcess.id"),
        .name = from_value_as<std::string>(v.get("name"), "SystemProcess.name"),
        .cpu = from_value_as<double>(v.get("cpu"), "SystemProcess.cpu"),
        .memory = from_value_as<double>(v.get("memory"), "SystemProcess.memory"),
        .memory_percent = from_value_as<std::optional<double>>(v.get("memory_percent"), "SystemProcess.memory_percent"),
    };
}

[[nodiscard]] inline Value to_value(const TrayItem& v) {
    return Value::object({
        {"id", to_value(v.id)},
        {"sni_id", to_value(v.sni_id)},
        {"title", to_value(v.title)},
        {"icon", to_value(v.icon)},
        {"status", to_value(v.status)},
        {"tooltip", to_value(v.tooltip)},
        {"has_menu", to_value(v.has_menu)},
        {"menu_only", to_value(v.menu_only)},
    });
}

[[nodiscard]] inline TrayItem from_value(const Value& v, std::type_identity<TrayItem>, std::string_view ctx) {
    if (v.as_object() == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return TrayItem{
        .id = from_value_as<std::string>(v.get("id"), "TrayItem.id"),
        .sni_id = from_value_as<std::optional<std::string>>(v.get("sni_id"), "TrayItem.sni_id"),
        .title = from_value_as<std::optional<std::string>>(v.get("title"), "TrayItem.title"),
        .icon = from_value_as<std::optional<std::string>>(v.get("icon"), "TrayItem.icon"),
        .status = from_value_as<std::string>(v.get("status"), "TrayItem.status"),
        .tooltip = from_value_as<std::optional<std::string>>(v.get("tooltip"), "TrayItem.tooltip"),
        .has_menu = from_value_as<bool>(v.get("has_menu"), "TrayItem.has_menu"),
        .menu_only = from_value_as<bool>(v.get("menu_only"), "TrayItem.menu_only"),
    };
}

enum class FieldKind : std::uint8_t {
    Constant,
    Value,
    List,
    Item,
    Record,
};

struct FieldSpec {
    std::string_view name;
    FieldKind kind;
    std::string_view list_target;
    std::string_view feed;
    bool writable;
};

struct ShapeSpec {
    std::string_view field;
    std::span<const std::string_view> required;
    std::span<const std::string_view> optional;
};

struct ServiceTable {
    std::string_view name;
    std::span<const FieldSpec> fields;
    std::span<const std::string_view> holds;
    std::span<const ShapeSpec> shapes;
};

namespace tables {

inline constexpr std::array<FieldSpec, 10> k_compositor_fields = {{
    {"available", FieldKind::Constant, "", "", false},
    {"name", FieldKind::Constant, "", "", false},
    {"workspaces", FieldKind::List, "", "", false},
    {"windows", FieldKind::List, "", "", false},
    {"focused_workspace", FieldKind::Item, "workspaces", "", false},
    {"focused_window", FieldKind::Item, "windows", "", false},
    {"keyboard_layout", FieldKind::Value, "", "", false},
    {"keyboard_layouts", FieldKind::Value, "", "", false},
    {"mode", FieldKind::Value, "", "", false},
    {"overview", FieldKind::Value, "", "", false},
}};
inline constexpr std::array<std::string_view, 7> k_compositor_workspaces_req = {"id", "index", "name", "output", "active", "focused", "urgent"};
inline constexpr std::array<std::string_view, 10> k_compositor_windows_req = {"id", "title", "app_id", "workspace", "output", "focused", "urgent", "floating", "fullscreen", "column"};
inline constexpr std::array<ShapeSpec, 2> k_compositor_shapes = {{
    {"workspaces", k_compositor_workspaces_req, {}},
    {"windows", k_compositor_windows_req, {}},
}};
inline constexpr ServiceTable kCompositor = {"compositor", k_compositor_fields, {}, k_compositor_shapes};

inline constexpr std::array<FieldSpec, 12> k_audio_fields = {{
    {"available", FieldKind::Value, "", "devices", false},
    {"sinks", FieldKind::List, "", "devices", false},
    {"sources", FieldKind::List, "", "devices", false},
    {"sink", FieldKind::Item, "sinks", "devices", false},
    {"source", FieldKind::Item, "sources", "devices", false},
    {"volume", FieldKind::Value, "", "devices", true},
    {"muted", FieldKind::Value, "", "devices", true},
    {"mic_volume", FieldKind::Value, "", "devices", true},
    {"mic_muted", FieldKind::Value, "", "devices", true},
    {"streams", FieldKind::List, "", "streams", false},
    {"recordings", FieldKind::List, "", "streams", false},
    {"max_volume", FieldKind::Value, "", "", false},
}};
inline constexpr std::array<std::string_view, 8> k_audio_sinks_req = {"id", "name", "icon", "volume", "muted", "default", "ports", "port"};
inline constexpr std::array<std::string_view, 2> k_audio_sinks_opt = {"short_name", "form_factor"};
inline constexpr std::array<std::string_view, 8> k_audio_sources_req = {"id", "name", "icon", "volume", "muted", "default", "ports", "port"};
inline constexpr std::array<std::string_view, 2> k_audio_sources_opt = {"short_name", "form_factor"};
inline constexpr std::array<std::string_view, 7> k_audio_streams_req = {"id", "app", "app_id", "title", "volume", "muted", "device"};
inline constexpr std::array<std::string_view, 7> k_audio_recordings_req = {"id", "app", "app_id", "title", "volume", "muted", "device"};
inline constexpr std::array<ShapeSpec, 4> k_audio_shapes = {{
    {"sinks", k_audio_sinks_req, k_audio_sinks_opt},
    {"sources", k_audio_sources_req, k_audio_sources_opt},
    {"streams", k_audio_streams_req, {}},
    {"recordings", k_audio_recordings_req, {}},
}};
inline constexpr ServiceTable kAudio = {"audio", k_audio_fields, {}, k_audio_shapes};

inline constexpr std::array<FieldSpec, 8> k_battery_fields = {{
    {"available", FieldKind::Value, "", "battery", false},
    {"percent", FieldKind::Value, "", "battery", false},
    {"state", FieldKind::Value, "", "battery", false},
    {"on_battery", FieldKind::Value, "", "battery", false},
    {"time_to_empty", FieldKind::Value, "", "battery", false},
    {"time_to_full", FieldKind::Value, "", "battery", false},
    {"rate", FieldKind::Value, "", "battery", false},
    {"devices", FieldKind::List, "", "battery", false},
}};
inline constexpr std::array<std::string_view, 6> k_battery_devices_req = {"id", "name", "kind", "percent", "state", "icon"};
inline constexpr std::array<ShapeSpec, 1> k_battery_shapes = {{
    {"devices", k_battery_devices_req, {}},
}};
inline constexpr ServiceTable kBattery = {"battery", k_battery_fields, {}, k_battery_shapes};

inline constexpr std::array<FieldSpec, 4> k_bluetooth_fields = {{
    {"available", FieldKind::Value, "", "devices", false},
    {"powered", FieldKind::Value, "", "devices", true},
    {"discovering", FieldKind::Value, "", "devices", false},
    {"devices", FieldKind::List, "", "devices", false},
}};
inline constexpr std::array<std::string_view, 1> k_bluetooth_holds = {"discovery"};
inline constexpr std::array<std::string_view, 8> k_bluetooth_devices_req = {"id", "name", "icon", "paired", "trusted", "connected", "busy", "battery"};
inline constexpr std::array<ShapeSpec, 1> k_bluetooth_shapes = {{
    {"devices", k_bluetooth_devices_req, {}},
}};
inline constexpr ServiceTable kBluetooth = {"bluetooth", k_bluetooth_fields, k_bluetooth_holds, k_bluetooth_shapes};

inline constexpr std::array<FieldSpec, 3> k_brightness_fields = {{
    {"available", FieldKind::Value, "", "levels", false},
    {"level", FieldKind::Value, "", "levels", true},
    {"displays", FieldKind::List, "", "levels", false},
}};
inline constexpr std::array<std::string_view, 1> k_brightness_holds = {"live"};
inline constexpr std::array<std::string_view, 5> k_brightness_displays_req = {"id", "name", "kind", "level", "output"};
inline constexpr std::array<ShapeSpec, 1> k_brightness_shapes = {{
    {"displays", k_brightness_displays_req, {}},
}};
inline constexpr ServiceTable kBrightness = {"brightness", k_brightness_fields, k_brightness_holds, k_brightness_shapes};

inline constexpr std::array<FieldSpec, 5> k_location_fields = {{
    {"available", FieldKind::Value, "", "location", false},
    {"latitude", FieldKind::Value, "", "location", false},
    {"longitude", FieldKind::Value, "", "location", false},
    {"accuracy", FieldKind::Value, "", "location", false},
    {"source", FieldKind::Value, "", "location", false},
}};
inline constexpr ServiceTable kLocation = {"location", k_location_fields, {}, {}};

inline constexpr std::array<FieldSpec, 4> k_media_fields = {{
    {"available", FieldKind::Value, "", "players", false},
    {"players", FieldKind::List, "", "players", false},
    {"player", FieldKind::Item, "players", "players", false},
    {"position", FieldKind::Value, "", "position", true},
}};
inline constexpr std::array<std::string_view, 14> k_media_players_req = {"id", "name", "app_id", "status", "title", "artist", "album", "art_url", "length", "volume", "shuffle", "repeat", "rate", "can"};
inline constexpr std::array<ShapeSpec, 1> k_media_shapes = {{
    {"players", k_media_players_req, {}},
}};
inline constexpr ServiceTable kMedia = {"media", k_media_fields, {}, k_media_shapes};

inline constexpr std::array<FieldSpec, 6> k_power_fields = {{
    {"available", FieldKind::Value, "", "", false},
    {"profile", FieldKind::Value, "", "power", true},
    {"profiles", FieldKind::Value, "", "power", false},
    {"degraded", FieldKind::Value, "", "power", false},
    {"can", FieldKind::Value, "", "power", false},
    {"stay_awake", FieldKind::Value, "", "", true},
}};
inline constexpr ServiceTable kPower = {"power", k_power_fields, {}, {}};

inline constexpr std::array<FieldSpec, 11> k_network_fields = {{
    {"available", FieldKind::Value, "", "", false},
    {"state", FieldKind::Value, "", "state", false},
    {"connectivity", FieldKind::Value, "", "state", false},
    {"links", FieldKind::List, "", "state", false},
    {"primary", FieldKind::Item, "links", "state", false},
    {"has_wifi", FieldKind::Value, "", "state", false},
    {"wifi_enabled", FieldKind::Value, "", "state", true},
    {"connections", FieldKind::List, "", "state", false},
    {"networks", FieldKind::List, "", "networks", false},
    {"rx_rate", FieldKind::Value, "", "rates", false},
    {"tx_rate", FieldKind::Value, "", "rates", false},
}};
inline constexpr std::array<std::string_view, 9> k_network_links_req = {"id", "kind", "name", "device", "strength", "addresses", "gateway", "dns", "hw_address"};
inline constexpr std::array<std::string_view, 4> k_network_connections_req = {"id", "name", "kind", "active"};
inline constexpr std::array<std::string_view, 7> k_network_networks_req = {"id", "ssid", "strength", "security", "band", "active", "known"};
inline constexpr std::array<ShapeSpec, 3> k_network_shapes = {{
    {"links", k_network_links_req, {}},
    {"connections", k_network_connections_req, {}},
    {"networks", k_network_networks_req, {}},
}};
inline constexpr ServiceTable kNetwork = {"network", k_network_fields, {}, k_network_shapes};

inline constexpr std::array<FieldSpec, 4> k_sensors_fields = {{
    {"available", FieldKind::Value, "", "sensors", false},
    {"readings", FieldKind::List, "", "sensors", false},
    {"cpu", FieldKind::Item, "readings", "sensors", false},
    {"temperature", FieldKind::Value, "", "sensors", false},
}};
inline constexpr std::array<std::string_view, 7> k_sensors_readings_req = {"id", "chip", "label", "kind", "value", "high", "critical"};
inline constexpr std::array<ShapeSpec, 1> k_sensors_shapes = {{
    {"readings", k_sensors_readings_req, {}},
}};
inline constexpr ServiceTable kSensors = {"sensors", k_sensors_fields, {}, k_sensors_shapes};

inline constexpr std::array<FieldSpec, 14> k_system_fields = {{
    {"available", FieldKind::Value, "", "totals", false},
    {"cpu", FieldKind::Value, "", "totals", false},
    {"cpu_history", FieldKind::Value, "", "totals", false},
    {"cpu_model", FieldKind::Value, "", "totals", false},
    {"threads", FieldKind::Value, "", "totals", false},
    {"memory", FieldKind::Record, "", "totals", false},
    {"swap", FieldKind::Record, "", "totals", false},
    {"load", FieldKind::Value, "", "totals", false},
    {"uptime", FieldKind::Value, "", "totals", false},
    {"interval", FieldKind::Value, "", "totals", false},
    {"cores", FieldKind::List, "", "details", false},
    {"cpu_frequency", FieldKind::Value, "", "details", false},
    {"disks", FieldKind::List, "", "details", false},
    {"processes", FieldKind::List, "", "processes", false},
}};
inline constexpr std::array<std::string_view, 5> k_system_memory_req = {"total", "used", "available", "cached", "percent"};
inline constexpr std::array<std::string_view, 3> k_system_swap_req = {"total", "used", "percent"};
inline constexpr std::array<std::string_view, 3> k_system_cores_req = {"id", "usage", "frequency"};
inline constexpr std::array<std::string_view, 8> k_system_disks_req = {"id", "mount", "device", "fs", "total", "used", "available", "percent"};
inline constexpr std::array<std::string_view, 5> k_system_processes_req = {"id", "name", "cpu", "memory", "memory_percent"};
inline constexpr std::array<ShapeSpec, 5> k_system_shapes = {{
    {"memory", k_system_memory_req, {}},
    {"swap", k_system_swap_req, {}},
    {"cores", k_system_cores_req, {}},
    {"disks", k_system_disks_req, {}},
    {"processes", k_system_processes_req, {}},
}};
inline constexpr ServiceTable kSystem = {"system", k_system_fields, {}, k_system_shapes};

inline constexpr std::array<FieldSpec, 2> k_tray_fields = {{
    {"available", FieldKind::Value, "", "tray", false},
    {"items", FieldKind::List, "", "tray", false},
}};
inline constexpr std::array<std::string_view, 8> k_tray_items_req = {"id", "sni_id", "title", "icon", "status", "tooltip", "has_menu", "menu_only"};
inline constexpr std::array<ShapeSpec, 1> k_tray_shapes = {{
    {"items", k_tray_items_req, {}},
}};
inline constexpr ServiceTable kTray = {"tray", k_tray_fields, {}, k_tray_shapes};

inline constexpr std::array<const ServiceTable*, 12> kAll = {&kCompositor, &kAudio, &kBattery, &kBluetooth, &kBrightness, &kLocation, &kMedia, &kPower, &kNetwork, &kSensors, &kSystem, &kTray};

} // namespace tables

} // namespace lunebar::contract::services
