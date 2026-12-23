#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/services/media/snapshot.hpp"
#include "lunebar/services/registry.hpp"

#include "service_fakes.hpp"

#include <memory>

namespace lunebar::app {

/// A media snapshot from a test's plain object: `{ available, players, current }`, players with
/// the field names of `Player` (`can` as an object; `position` in seconds, read at `now`). Without
/// `current`, the one the service would pick.
[[nodiscard]] services::media::Snapshot media_snapshot_of(const contract::Value& value,
                                                          core::Clock::time_point now);

/// The fake of `svc.media`: its first snapshot replaces the real backend. Its requests are read as
/// text (`describe`); it follows `{ players, position }`.
class MediaFake final : public ServiceFake {
public:
    MediaFake(services::Registry& registry, core::Scheduler& scheduler)
        : registry_(registry), scheduler_(scheduler),
          fake_(std::make_shared<services::media::FakeBackend>(scheduler)) {}

    void set(const contract::Value& snapshot) override;
    bool set_on_follow(const contract::Value& snapshot) override;
    contract::Value take_requests() override;
    contract::Value following() override;

private:
    services::Registry& registry_;
    core::Scheduler& scheduler_;
    std::shared_ptr<services::media::FakeBackend> fake_;
    bool installed_ = false;
};

} // namespace lunebar::app
