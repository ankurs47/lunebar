#pragma once

#include "lunebar/core/files.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/services/location/snapshot.hpp"
#include "lunebar/services/registry.hpp"
#include "lunebar/services/service.hpp"
#include "lunebar/services/source.hpp"

#include <memory>

namespace lunebar::services::location {

/// `svc.location`: where the machine is, from GeoClue or the time zone. One feed, `location`,
/// keeps the backend locating; fields stay pending until its first answer.
class LocationService final : public Service {
public:
    [[nodiscard]] static std::shared_ptr<LocationService> make(core::Scheduler& scheduler,
                                                               std::shared_ptr<Backend> backend);

    /// Swaps the backend: tests fake the location with it.
    void use_backend(std::shared_ptr<Backend> backend) { backed_->use_backend(std::move(backend)); }

    [[nodiscard]] std::shared_ptr<Published> published() const override {
        return backed_->published();
    }
    [[nodiscard]] std::shared_ptr<Feeds> feeds() const override { return backed_->feeds(); }

private:
    LocationService() = default;

    std::shared_ptr<Backed<Snapshot, bool>> backed_;
};

/// The registry's entry for the real service: made when first asked for, locating through
/// GeoClue on the system bus and the time zone, read on `pool` and watched with `watcher`.
[[nodiscard]] ServiceSpec spec(core::Scheduler& scheduler, core::ThreadPool& pool,
                               core::FileWatcher& watcher);

} // namespace lunebar::services::location
