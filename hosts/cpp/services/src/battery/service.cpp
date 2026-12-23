#include "lunebar/services/battery/service.hpp"

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/services/battery/upower.hpp"

#include <algorithm>
#include <functional>
#include <tuple>

namespace lunebar::services::battery {

using contract::Value;

namespace {

Value number(const std::optional<double>& value) {
    return value ? Value(*value) : Value();
}

Value text(const std::optional<std::string>& value) {
    return value ? Value(*value) : Value();
}

// Present devices other than the AC adapter: laptop batteries first, then by kind and name.
std::vector<const Device*> listed(const std::vector<Device>& devices) {
    std::vector<const Device*> list;
    for (const auto& device : devices) {
        if (device.present && device.kind != "line_power") {
            list.push_back(&device);
        }
    }
    const auto order = [](const Device* device) {
        return std::tuple(device->kind != "battery", device->kind, device->name, device->id);
    };
    std::ranges::sort(list, {}, order);
    return list;
}

Value device_value(const Device& device) {
    return Value::object({{"id", device.id},
                          {"name", text(device.name)},
                          {"kind", std::string(device.kind)},
                          {"percent", number(device.percent)},
                          {"state", std::string(device.state)},
                          {"icon", text(device.icon)}});
}

// The fields' values in the table's order. Without a laptop battery the display device's fields
// are neutral; the devices are listed whenever UPower runs.
std::vector<Value> values_of(const Snapshot& snapshot) {
    const auto* const laptop =
        snapshot.display && snapshot.display->kind == "battery" && snapshot.display->present
            ? &*snapshot.display
            : nullptr;
    const auto from_laptop = [&](std::optional<double> Device::* field) {
        return laptop != nullptr ? number(laptop->*field) : Value();
    };
    contract::ValueArray devices;
    for (const auto* const device : listed(snapshot.devices)) {
        devices.push_back(device_value(*device));
    }
    return {Value(laptop != nullptr),
            from_laptop(&Device::percent),
            laptop != nullptr ? Value(std::string(laptop->state)) : Value(),
            Value(laptop != nullptr && snapshot.on_battery),
            from_laptop(&Device::time_to_empty),
            from_laptop(&Device::time_to_full),
            from_laptop(&Device::rate),
            Value::array(std::move(devices))};
}

} // namespace

std::shared_ptr<BatteryService> BatteryService::make(core::Scheduler& scheduler,
                                                     std::shared_ptr<Backend> backend) {
    const std::shared_ptr<BatteryService> service(new BatteryService());
    service->backed_ = Backed<Snapshot, bool>::make(
        scheduler, contract::services::tables::kBattery, std::move(backend),
        [](const Feeds& feeds) { return feeds.running("battery"); }, values_of);
    return service;
}

ServiceSpec spec(core::Scheduler& scheduler) {
    return {.name = "battery",
            .options = {},
            .check = [](std::string_view, const Value&) -> std::expected<void, std::string> {
                return std::unexpected("not an option");
            },
            .lingers = true,
            .make = [&scheduler]() -> std::shared_ptr<Service> {
                return BatteryService::make(scheduler,
                                            UPower::make(scheduler, platform::dbus::Bus::system()));
            }};
}

} // namespace lunebar::services::battery
