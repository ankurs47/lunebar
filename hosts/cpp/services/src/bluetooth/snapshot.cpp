#include "lunebar/services/bluetooth/snapshot.hpp"

#include "lunebar/core/error.hpp"

#include <algorithm>
#include <format>

namespace lunebar::services::bluetooth {

namespace {

// The error a request ends with, if the fake refuses it.
using Refusal = std::optional<std::string>;

Device* find(Snapshot& snapshot, const std::string& id) {
    const auto found = std::ranges::find(snapshot.devices, id, &Device::id);
    return found == snapshot.devices.end() ? nullptr : &*found;
}

// Connecting and pairing need the adapter on.
Refusal apply_to_device(Snapshot& snapshot, const Request& request) {
    auto* const device = find(snapshot, request.device);
    const bool needs_power =
        request.type == Request::Type::Connect || request.type == Request::Type::Pair;
    if (needs_power && !snapshot.powered) {
        return "Not Ready";
    }
    if (device == nullptr) {
        return "no such device";
    }
    switch (request.type) {
    case Request::Type::SetTrusted:
        device->trusted = request.on;
        break;
    case Request::Type::Connect:
        device->connected = true;
        break;
    case Request::Type::Disconnect:
        device->connected = false;
        break;
    case Request::Type::Pair:
        device->paired = true;
        device->trusted = true;
        break;
    case Request::Type::Forget:
        std::erase_if(snapshot.devices,
                      [&](const Device& each) { return each.id == request.device; });
        break;
    case Request::Type::SetPowered:
        break;
    }
    return std::nullopt;
}

Refusal apply(Snapshot& snapshot, const Request& request) {
    if (!snapshot.available) {
        return "no Bluetooth adapter";
    }
    if (request.type == Request::Type::SetPowered) {
        snapshot.powered = request.on;
        snapshot.discovering = snapshot.discovering && request.on;
        return std::nullopt;
    }
    return apply_to_device(snapshot, request);
}

Write refused(std::string reason) {
    throw core::Error::failed(std::move(reason));
    co_return;
}

} // namespace

std::string describe(const Request& request) {
    switch (request.type) {
    case Request::Type::SetPowered:
        return std::format("SetPowered({})", request.on);
    case Request::Type::SetTrusted:
        return std::format("SetTrusted(\"{}\", {})", request.device, request.on);
    case Request::Type::Connect:
        return std::format("Connect(\"{}\")", request.device);
    case Request::Type::Disconnect:
        return std::format("Disconnect(\"{}\")", request.device);
    case Request::Type::Pair:
        return std::format("Pair(\"{}\")", request.device);
    case Request::Type::Forget:
        return std::format("Forget(\"{}\")", request.device);
    }
    return {};
}

Write FakeBackend::send(Request request) {
    record(request);
    const auto refusal = update([&](Snapshot& snapshot) { return apply(snapshot, request); });
    return refusal ? refused(*refusal) : nothing_sent();
}

} // namespace lunebar::services::bluetooth
