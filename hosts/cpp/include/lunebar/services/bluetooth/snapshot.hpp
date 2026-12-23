#pragma once

#include "lunebar/services/setter.hpp"
#include "lunebar/services/source.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lunebar::services::bluetooth {

/// A device the adapter knows: paired, connected, or found by a scan with a name.
struct Device {
    /// Its address, `AA:BB:CC:DD:EE:FF`.
    std::string id;
    /// Its alias: the name the user gave it, else its own.
    std::string name;
    /// BlueZ's icon name, such as `audio-headset`.
    std::optional<std::string> icon;
    bool paired = false;
    bool trusted = false;
    bool connected = false;
    /// A connect, disconnect or pair from Lunebar is under way.
    bool busy = false;
    /// Percent, where the device reports it.
    std::optional<double> battery;

    [[nodiscard]] bool operator==(const Device&) const = default;
};

/// What BlueZ last told the backend. Kept while stopped.
struct Snapshot {
    /// There is an adapter.
    bool available = false;
    bool powered = false;
    bool discovering = false;
    /// Connected first, then paired, then by name.
    std::vector<Device> devices;

    [[nodiscard]] bool operator==(const Snapshot&) const = default;
};

/// What the backend follows: the adapter and devices, and whether to scan.
struct Follow {
    bool devices = false;
    bool discovery = false;

    [[nodiscard]] bool any() const noexcept { return devices || discovery; }
    [[nodiscard]] bool operator==(const Follow&) const = default;
};

/// Devices by address.
struct Request {
    enum class Type : unsigned char {
        SetPowered,
        SetTrusted,
        Connect,
        Disconnect,
        /// Pairs, then trusts it, so it may connect again on its own.
        Pair,
        /// Removes the device and its pairing.
        Forget,
    };

    Type type = Type::Connect;
    bool on = false;
    /// The device's address.
    std::string device;

    [[nodiscard]] static Request set_powered(bool on) {
        auto request = of(Type::SetPowered, {});
        request.on = on;
        return request;
    }
    [[nodiscard]] static Request set_trusted(std::string device, bool on) {
        auto request = of(Type::SetTrusted, std::move(device));
        request.on = on;
        return request;
    }
    [[nodiscard]] static Request connect(std::string device) {
        return of(Type::Connect, std::move(device));
    }
    [[nodiscard]] static Request disconnect(std::string device) {
        return of(Type::Disconnect, std::move(device));
    }
    [[nodiscard]] static Request pair(std::string device) {
        return of(Type::Pair, std::move(device));
    }
    [[nodiscard]] static Request forget(std::string device) {
        return of(Type::Forget, std::move(device));
    }

    [[nodiscard]] bool operator==(const Request&) const = default;

private:
    [[nodiscard]] static Request of(Type type, std::string device) {
        Request request;
        request.type = type;
        request.device = std::move(device);
        return request;
    }
};

/// A request as text, for logs and for tests: `SetTrusted("AA:BB", true)`.
[[nodiscard]] std::string describe(const Request& request);

/// Connects and follows what its `Follow` says; disconnects when it says nothing.
class Backend : public Source<Snapshot, Follow> {
public:
    /// Sends `request`; the write ends once the daemon has answered, or fails with a reason a
    /// person can read.
    [[nodiscard]] virtual Write send(Request request) = 0;
};

/// A backend for tests and `lunebar --test`: the test sets the snapshot and reads back what was
/// followed and asked. Requests are applied to the snapshot as BlueZ would confirm them; acting on
/// a device while the adapter is off fails as it would.
class FakeBackend final : public FakeSource<Backend, Snapshot, Follow, Request> {
public:
    Write send(Request request) override;
};

} // namespace lunebar::services::bluetooth
