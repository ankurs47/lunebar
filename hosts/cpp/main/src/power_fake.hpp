#pragma once

#include "lunebar/services/power/snapshot.hpp"
#include "lunebar/services/registry.hpp"

#include "service_fakes.hpp"

#include <memory>

namespace lunebar::app {

/// A power snapshot from a test's plain object: `{ logind, profile, profiles, degraded, can,
/// stay_awake }`; `can` allows everything unless given.
[[nodiscard]] services::power::Snapshot power_snapshot_of(const contract::Value& value);

/// The fake of `svc.power`: its first snapshot replaces the real backend. Its requests are the
/// profiles asked for, the actions taken (`power_off`), and `stay_awake on` or `off`.
class PowerFake final : public ServiceFake {
public:
    explicit PowerFake(services::Registry& registry) : registry_(registry) {}

    void set(const contract::Value& snapshot) override;
    contract::Value take_requests() override;
    contract::Value following() override;

private:
    services::Registry& registry_;
    std::shared_ptr<services::power::FakeBackend> fake_ =
        std::make_shared<services::power::FakeBackend>();
    bool installed_ = false;
};

} // namespace lunebar::app
