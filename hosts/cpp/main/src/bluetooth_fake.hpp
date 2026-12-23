#pragma once

#include "lunebar/services/bluetooth/snapshot.hpp"
#include "lunebar/services/registry.hpp"

#include "service_fakes.hpp"

#include <memory>

namespace lunebar::app {

/// A bluetooth snapshot from a test's plain object, with the service's field names: `{ available,
/// powered, discovering, devices }`, devices as published (`id`, `name`, `icon`, `paired`, ...).
[[nodiscard]] services::bluetooth::Snapshot bluetooth_snapshot_of(const contract::Value& value);

/// The fake of `svc.bluetooth`: its first snapshot replaces the real backend. Its requests are read
/// as text (`describe`); it follows `{ devices, discovery }`.
class BluetoothFake final : public ServiceFake {
public:
    explicit BluetoothFake(services::Registry& registry) : registry_(registry) {}

    void set(const contract::Value& snapshot) override;
    bool set_on_follow(const contract::Value& snapshot) override;
    contract::Value take_requests() override;
    contract::Value following() override;

private:
    services::Registry& registry_;
    std::shared_ptr<services::bluetooth::FakeBackend> fake_ =
        std::make_shared<services::bluetooth::FakeBackend>();
    bool installed_ = false;
};

} // namespace lunebar::app
