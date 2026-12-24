#pragma once

#include "lunebar/services/battery/snapshot.hpp"
#include "lunebar/services/registry.hpp"

#include "service_fakes.hpp"

#include <memory>

namespace lunebar::app {

/// A battery snapshot from a test's plain object: `{ on_battery, display, devices }`, devices with
/// the field names of `Device` (`display: null` for UPower not running).
[[nodiscard]] services::battery::Snapshot battery_snapshot_of(const contract::Value& value);

/// The fake of `svc.battery`: its first snapshot replaces the real backend. It takes no requests;
/// it follows a bool.
class BatteryFake final : public ServiceFake {
public:
    explicit BatteryFake(services::Registry& registry) : registry_(registry) {}

    void set(const contract::Value& snapshot) override;
    contract::Value take_requests() override { return contract::Value::array({}); }
    contract::Value following() override;

private:
    services::Registry& registry_;
    std::shared_ptr<services::battery::FakeBackend> fake_ =
        std::make_shared<services::battery::FakeBackend>();
    bool installed_ = false;
};

} // namespace lunebar::app
