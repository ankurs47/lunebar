#include "values.hpp"

namespace lunebar::services::bluetooth {

using contract::Value;
using contract::ValueArray;

namespace {

Value device_value(const Device& device) {
    return Value::object({{"id", Value(device.id)},
                          {"name", Value(device.name)},
                          {"icon", device.icon ? Value(*device.icon) : Value()},
                          {"paired", Value(device.paired)},
                          {"trusted", Value(device.trusted)},
                          {"connected", Value(device.connected)},
                          {"busy", Value(device.busy)},
                          {"battery", device.battery ? Value(*device.battery) : Value()}});
}

} // namespace

std::vector<Value> values_of(const Snapshot& snapshot) {
    ValueArray devices;
    for (const auto& device : snapshot.devices) {
        devices.push_back(device_value(device));
    }
    return {Value(snapshot.available), Value(snapshot.powered), Value(snapshot.discovering),
            Value::array(std::move(devices))};
}

} // namespace lunebar::services::bluetooth
