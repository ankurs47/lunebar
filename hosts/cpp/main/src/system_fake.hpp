#pragma once

#include "lunebar/services/registry.hpp"
#include "lunebar/services/system/snapshot.hpp"

#include "service_fakes.hpp"

#include <memory>

namespace lunebar::app {

/// A system snapshot from a test's plain object, with the field names of the snapshot; `memory` is
/// `{ total, available, cached, swap_total, swap_free }`, `load` an array of three.
[[nodiscard]] services::system::Snapshot system_snapshot_of(const contract::Value& value);

/// The fake of `svc.system`: its first snapshot replaces the real backend.
class SystemFake final : public ServiceFake {
public:
    explicit SystemFake(services::Registry& registry) : registry_(registry) {}

    void set(const contract::Value& snapshot) override;
    contract::Value take_requests() override;
    contract::Value following() override;

private:
    services::Registry& registry_;
    std::shared_ptr<services::system::FakeBackend> fake_ =
        std::make_shared<services::system::FakeBackend>();
    bool installed_ = false;
};

} // namespace lunebar::app
