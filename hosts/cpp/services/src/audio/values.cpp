#include "values.hpp"

#include <algorithm>

namespace lunebar::services::audio {

using contract::Value;
using contract::ValueArray;

namespace {

Value text(const std::optional<std::string>& value) {
    return value ? Value(*value) : Value();
}

Value number(const std::optional<double>& value) {
    return value ? Value(*value) : Value();
}

const Device* find(const std::vector<Device>& list, const std::optional<std::string>& id) {
    if (!id) {
        return nullptr;
    }
    const auto found = std::ranges::find(list, *id, &Device::id);
    return found == list.end() ? nullptr : &*found;
}

Value port_value(const Port& port) {
    return Value::object({{"id", Value(port.id)},
                          {"name", Value(port.name)},
                          {"available", Value(port.available)},
                          {"kind", text(port.kind)}});
}

Value device_value(const Device& device, bool is_default) {
    ValueArray ports;
    for (const auto& port : device.ports) {
        ports.push_back(port_value(port));
    }
    return Value::object({{"id", Value(device.id)},
                          {"name", Value(device.name)},
                          {"short_name", Value(device.short_name)},
                          {"icon", text(device.icon)},
                          {"form_factor", text(device.form_factor)},
                          {"volume", number(device.volume)},
                          {"muted", Value(device.muted)},
                          {"default", Value(is_default)},
                          {"ports", Value::array(std::move(ports))},
                          {"port", text(device.port)}});
}

Value devices_value(const std::vector<Device>& list, const Device* standing) {
    ValueArray devices;
    for (const auto& device : list) {
        devices.push_back(device_value(device, standing != nullptr && standing->id == device.id));
    }
    return Value::array(std::move(devices));
}

Value stream_value(const Stream& stream) {
    return Value::object({{"id", Value(static_cast<std::int64_t>(stream.id))},
                          {"app", text(stream.app)},
                          {"app_id", text(stream.app_id)},
                          {"title", text(stream.title)},
                          {"volume", number(stream.volume)},
                          {"muted", Value(stream.muted)},
                          {"device", text(stream.device)}});
}

Value streams_value(const std::vector<Stream>& streams) {
    ValueArray values;
    for (const auto& stream : streams) {
        values.push_back(stream_value(stream));
    }
    return Value::array(std::move(values));
}

} // namespace

std::vector<Value> values_of(const Snapshot& snapshot, double max_volume) {
    const auto* const sink = find(snapshot.sinks, snapshot.default_sink);
    const auto* const source = find(snapshot.sources, snapshot.default_source);
    const auto level = [](const Device* device) {
        return device != nullptr ? number(device->volume) : Value();
    };
    const auto muted = [](const Device* device) {
        return Value(device != nullptr && device->muted);
    };
    const auto id = [](const Device* device) {
        return device != nullptr ? Value(device->id) : Value();
    };
    return {Value(snapshot.available),
            devices_value(snapshot.sinks, sink),
            devices_value(snapshot.sources, source),
            id(sink),
            id(source),
            level(sink),
            muted(sink),
            level(source),
            muted(source),
            streams_value(snapshot.streams),
            streams_value(snapshot.recordings),
            Value(max_volume)};
}

} // namespace lunebar::services::audio
