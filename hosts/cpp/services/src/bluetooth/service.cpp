#include "lunebar/services/bluetooth/service.hpp"

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/arguments.hpp"
#include "lunebar/services/bluetooth/bluez.hpp"

#include "values.hpp"

#include <format>

namespace lunebar::services::bluetooth {

using contract::HostError;
using contract::Value;

namespace {

constexpr std::string_view kDevices = "devices";
constexpr std::string_view kTrustedPrefix = "trusted/";

Follow follow_of(const Feeds& feeds) {
    return {.devices = feeds.running("devices"), .discovery = feeds.running("discovery")};
}

struct Call {
    Request request;
    // What an error names the method as: `connect` rather than `connect_device`.
    std::string_view action;
};

Call call_of(std::string_view method, const contract::ValueArray& args) {
    const auto id = id_argument("bluetooth", method, args, 0);
    if (method == "connect_device") {
        return {Request::connect(id), "connect"};
    }
    if (method == "disconnect_device") {
        return {Request::disconnect(id), "disconnect"};
    }
    if (method == "pair_device") {
        return {Request::pair(id), "pair"};
    }
    if (method == "forget_device") {
        return {Request::forget(id), "forget"};
    }
    throw HostError::invalid(std::format("bluetooth: no method '{}'", method));
}

} // namespace

std::shared_ptr<BluetoothService> BluetoothService::make(core::Scheduler& scheduler,
                                                         std::shared_ptr<Backend> backend) {
    const std::shared_ptr<BluetoothService> service(new BluetoothService(scheduler));
    service->backend_ = backend;
    service->backed_ =
        Backed<Snapshot, Follow>::make(scheduler, contract::services::tables::kBluetooth,
                                       std::move(backend), follow_of, values_of);
    // Each coalesced write asks the current backend: the adapter's power, or a device's trust.
    service->setter_ = Setter::make(
        "bluetooth",
        [weak = std::weak_ptr(service)](const std::string& key, const Value& value) -> Write {
            const auto self = weak.lock();
            if (!self) {
                return nothing_sent();
            }
            const auto on = value.as_bool().value_or(true);
            if (key.starts_with(kTrustedPrefix)) {
                return self->backend_->send(
                    Request::set_trusted(key.substr(kTrustedPrefix.size()), on));
            }
            return self->backend_->send(Request::set_powered(on));
        });
    return service;
}

void BluetoothService::use_backend(std::shared_ptr<Backend> backend) {
    backend_ = backend;
    backed_->use_backend(std::move(backend));
}

core::Task<Value> BluetoothService::call_async(std::string method, contract::ValueArray args,
                                               std::stop_token stop) {
    const auto call = call_of(method, args);
    // A backend that answers at once (a fake) still answers on the next turn, so the caller can
    // drop the call before its answer.
    co_await core::sleep_for(scheduler_, std::chrono::milliseconds::zero(), stop);
    co_return co_await backed_->run_async(std::string(call.action), std::string(kDevices),
                                          backend_->send(call.request));
}

void BluetoothService::write(std::optional<std::string_view> list, const Value& id,
                             std::string_view field, const Value& value) {
    const auto on = value.as_bool();
    const auto snapshot = backend_->snapshot();
    std::string key;
    bool current = false;
    if (!list && field == "powered") {
        key = "powered";
        current = snapshot.powered;
    } else if (list == kDevices && field == "trusted") {
        const auto address = id.as_str().value_or("");
        const auto found = std::ranges::find(snapshot.devices, address, &Device::id);
        if (found == snapshot.devices.end()) {
            throw HostError::invalid(std::format("bluetooth: no device {}", address));
        }
        key = std::string(kTrustedPrefix) + found->id;
        current = found->trusted;
    } else {
        throw HostError::invalid(std::format("bluetooth: {} isn't writable", field));
    }
    if (!on) {
        throw HostError::invalid(std::format("bluetooth: {}: true or false", field));
    }
    backed_->feeds()->touch(std::string(kDevices));
    setter_->write(key, Value(*on), Value(current));
}

ServiceSpec spec(core::Scheduler& scheduler) {
    return {.name = "bluetooth",
            .options = {},
            .check = [](std::string_view, const Value&) -> std::expected<void, std::string> {
                return std::unexpected("not an option");
            },
            .lingers = true,
            .make = [&scheduler]() -> std::shared_ptr<Service> {
                return BluetoothService::make(
                    scheduler, Bluez::make(scheduler, platform::dbus::Bus::system()));
            }};
}

} // namespace lunebar::services::bluetooth
