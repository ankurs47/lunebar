#pragma once

#include "lunebar/services/brightness/snapshot.hpp"
#include "lunebar/services/registry.hpp"

#include "service_fakes.hpp"

#include <memory>

namespace lunebar::app {

/// A brightness snapshot from a test's plain object: `{ displays: [{ id, name, kind, level,
/// output }] }`.
[[nodiscard]] services::brightness::Snapshot brightness_snapshot_of(const contract::Value& value);

/// The fake of `svc.brightness`: its first snapshot replaces the real backend. Its requests are
/// `[id, level]` pairs, and `["ddc", 0 or 1]` for the option; it follows `{ levels, live }`.
class BrightnessFake final : public ServiceFake {
public:
    explicit BrightnessFake(services::Registry& registry) : registry_(registry) {}

    void set(const contract::Value& snapshot) override;
    bool set_on_follow(const contract::Value& snapshot) override;
    contract::Value take_requests() override;
    contract::Value following() override;

private:
    services::Registry& registry_;
    std::shared_ptr<services::brightness::FakeBackend> fake_ =
        std::make_shared<services::brightness::FakeBackend>();
    bool installed_ = false;
};

} // namespace lunebar::app
