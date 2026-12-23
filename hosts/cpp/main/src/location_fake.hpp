#pragma once

#include "lunebar/services/location/snapshot.hpp"
#include "lunebar/services/registry.hpp"

#include "service_fakes.hpp"

#include <memory>

namespace lunebar::app {

/// A location from a test's plain object, `{ latitude, longitude, accuracy, source }`; `null`, or
/// no latitude or longitude, for no location.
[[nodiscard]] services::location::Snapshot location_snapshot_of(const contract::Value& value);

/// The fake of `svc.location`: its first snapshot replaces the real backend. It takes no
/// requests; it follows a bool.
class LocationFake final : public ServiceFake {
public:
    explicit LocationFake(services::Registry& registry) : registry_(registry) {}

    void set(const contract::Value& snapshot) override;
    contract::Value take_requests() override { return contract::Value::array({}); }
    contract::Value following() override;

private:
    services::Registry& registry_;
    std::shared_ptr<services::location::FakeBackend> fake_ =
        std::make_shared<services::location::FakeBackend>();
    bool installed_ = false;
};

} // namespace lunebar::app
