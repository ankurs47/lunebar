#pragma once

#include "lunebar/services/registry.hpp"
#include "lunebar/services/sensors/snapshot.hpp"

#include "service_fakes.hpp"

#include <memory>

namespace lunebar::app {

/// A sensors snapshot from a test's plain object: `{ readings: [{ id, chip, label, kind, value,
/// high, critical }] }`, `kind` one of the names of `sensors::Kind`.
[[nodiscard]] services::sensors::Snapshot sensors_snapshot_of(const contract::Value& value);

/// The fake of `svc.sensors`: its first snapshot replaces the real backend. Its requests are the
/// intervals set, in seconds; it follows a bool.
class SensorsFake final : public ServiceFake {
public:
    explicit SensorsFake(services::Registry& registry) : registry_(registry) {}

    void set(const contract::Value& snapshot) override;
    contract::Value take_requests() override;
    contract::Value following() override;

private:
    services::Registry& registry_;
    std::shared_ptr<services::sensors::FakeBackend> fake_ =
        std::make_shared<services::sensors::FakeBackend>();
    bool installed_ = false;
};

} // namespace lunebar::app
