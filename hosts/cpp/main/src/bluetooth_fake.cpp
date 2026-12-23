#include "bluetooth_fake.hpp"

#include "lunebar/services/bluetooth/service.hpp"

#include "fake_fields.hpp"

namespace lunebar::app {

using contract::Value;
using namespace services::bluetooth;

namespace {

Device device_of(const Value& value) {
    Device device;
    device.id = text(value, "id").value_or("");
    device.name = text(value, "name").value_or("");
    device.icon = text(value, "icon");
    device.paired = value.get("paired").as_bool().value_or(false);
    device.trusted = value.get("trusted").as_bool().value_or(false);
    device.connected = value.get("connected").as_bool().value_or(false);
    device.busy = value.get("busy").as_bool().value_or(false);
    device.battery = value.get("battery").as_f64();
    return device;
}

} // namespace

Snapshot bluetooth_snapshot_of(const Value& value) {
    Snapshot snapshot;
    snapshot.available = value.get("available").as_bool().value_or(true);
    snapshot.powered = value.get("powered").as_bool().value_or(true);
    snapshot.discovering = value.get("discovering").as_bool().value_or(false);
    for (const auto& device : value.get("devices").items()) {
        snapshot.devices.push_back(device_of(device));
    }
    return snapshot;
}

void BluetoothFake::set(const Value& snapshot) {
    fake_->set(bluetooth_snapshot_of(snapshot));
    if (!std::exchange(installed_, true)) {
        registry_.typed<BluetoothService>("bluetooth")->use_backend(fake_);
    }
}

bool BluetoothFake::set_on_follow(const Value& snapshot) {
    fake_->set_on_follow(bluetooth_snapshot_of(snapshot));
    return true;
}

Value BluetoothFake::take_requests() {
    contract::ValueArray requests;
    for (const auto& request : fake_->take_requests()) {
        requests.emplace_back(describe(request));
    }
    return Value::array(std::move(requests));
}

Value BluetoothFake::following() {
    const auto& follow = fake_->following();
    return Value::object(
        {{"devices", Value(follow.devices)}, {"discovery", Value(follow.discovery)}});
}

} // namespace lunebar::app
