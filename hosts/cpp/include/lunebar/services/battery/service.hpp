#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/services/battery/snapshot.hpp"
#include "lunebar/services/registry.hpp"
#include "lunebar/services/service.hpp"
#include "lunebar/services/source.hpp"

#include <memory>

namespace lunebar::services::battery {

/// `svc.battery`: the laptop's battery from UPower's display device, and every device with a
/// battery as a list. One feed, `battery`, keeps the backend following UPower; `available` needs
/// the display device's properties, so it belongs to the feed too.
class BatteryService final : public Service {
public:
    [[nodiscard]] static std::shared_ptr<BatteryService> make(core::Scheduler& scheduler,
                                                              std::shared_ptr<Backend> backend);

    /// Swaps the backend: tests fake UPower with it.
    void use_backend(std::shared_ptr<Backend> backend) { backed_->use_backend(std::move(backend)); }

    [[nodiscard]] std::shared_ptr<Published> published() const override {
        return backed_->published();
    }
    [[nodiscard]] std::shared_ptr<Feeds> feeds() const override { return backed_->feeds(); }

private:
    BatteryService() = default;

    std::shared_ptr<Backed<Snapshot, bool>> backed_;
};

/// The registry's entry for the real service: made when first asked for, following UPower on the
/// system bus.
[[nodiscard]] ServiceSpec spec(core::Scheduler& scheduler);

} // namespace lunebar::services::battery
