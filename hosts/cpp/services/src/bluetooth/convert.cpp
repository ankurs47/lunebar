#include "lunebar/services/bluetooth/convert.hpp"

#include <algorithm>
#include <cctype>

namespace lunebar::services::bluetooth {

using platform::dbus::Json;

namespace {

const Json* interface_of(const Json& object, std::string_view name) {
    const auto found = object.find(name);
    return found == object.end() ? nullptr : &*found;
}

bool flag(const Json& properties, std::string_view name) {
    const auto found = properties.find(name);
    return found != properties.end() && found->is_boolean() && found->get<bool>();
}

// A string property, unless empty.
std::optional<std::string> text(const Json& properties, std::string_view name) {
    const auto found = properties.find(name);
    if (found == properties.end() || !found->is_string() || found->get<std::string>().empty()) {
        return std::nullopt;
    }
    return found->get<std::string>();
}

bool of_adapter(const Json& device, std::string_view adapter) {
    return text(device, "Adapter") == adapter;
}

std::optional<Device> device_of(const Json& object,
                                const std::set<std::string, std::less<>>& busy) {
    const auto* const properties = interface_of(object, kDeviceInterface);
    const auto id = properties != nullptr ? text(*properties, "Address") : std::nullopt;
    if (!id) {
        return std::nullopt;
    }
    const bool paired = flag(*properties, "Paired");
    const bool connected = flag(*properties, "Connected");
    if (!(text(*properties, "Name") || paired || connected)) {
        return std::nullopt;
    }
    Device device;
    device.id = *id;
    device.name = text(*properties, "Alias").value_or(*id);
    device.icon = text(*properties, "Icon");
    device.paired = paired;
    device.trusted = flag(*properties, "Trusted");
    device.connected = connected;
    device.busy = busy.contains(*id);
    if (const auto* const battery = interface_of(object, kBatteryInterface)) {
        if (const auto percentage = battery->find("Percentage");
            percentage != battery->end() && percentage->is_number()) {
            device.battery = percentage->get<double>();
        }
    }
    return device;
}

std::string lowered(std::string text) {
    std::ranges::transform(text, text.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

// Connected first, then paired, then by name.
auto order(const Device& device) {
    return std::tuple(!device.connected, !device.paired, lowered(device.name), device.id);
}

} // namespace

std::optional<std::string> adapter_path(const Json& tree) {
    std::optional<std::string> first;
    for (const auto& [path, object] : tree.items()) {
        if (interface_of(object, kAdapterInterface) != nullptr && (!first || path < *first)) {
            first = path;
        }
    }
    return first;
}

Snapshot snapshot_of(const Json& tree, const std::set<std::string, std::less<>>& busy) {
    const auto adapter = adapter_path(tree);
    if (!adapter) {
        return {};
    }
    const auto& properties = *interface_of(tree.at(*adapter), kAdapterInterface);
    Snapshot snapshot;
    snapshot.available = true;
    snapshot.powered = flag(properties, "Powered");
    snapshot.discovering = flag(properties, "Discovering");
    for (const auto& [path, object] : tree.items()) {
        const auto* const device = interface_of(object, kDeviceInterface);
        if (device != nullptr && of_adapter(*device, *adapter)) {
            if (auto found = device_of(object, busy)) {
                snapshot.devices.push_back(std::move(*found));
            }
        }
    }
    std::ranges::sort(snapshot.devices, {}, order);
    return snapshot;
}

std::optional<std::string> device_path(const Json& tree, std::string_view address) {
    const auto adapter = adapter_path(tree);
    if (!adapter) {
        return std::nullopt;
    }
    for (const auto& [path, object] : tree.items()) {
        const auto* const device = interface_of(object, kDeviceInterface);
        if (device != nullptr && of_adapter(*device, *adapter) &&
            text(*device, "Address") == address) {
            return path;
        }
    }
    return std::nullopt;
}

} // namespace lunebar::services::bluetooth
