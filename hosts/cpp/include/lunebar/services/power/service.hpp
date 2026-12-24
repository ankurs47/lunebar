#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/services/power/snapshot.hpp"
#include "lunebar/services/registry.hpp"
#include "lunebar/services/service.hpp"
#include "lunebar/services/setter.hpp"
#include "lunebar/services/source.hpp"

#include <memory>

namespace lunebar::services::power {

/// `svc.power`: logind's presence as `available`, power-profiles-daemon's profile and logind's
/// permissions in the `power` feed, the profile written through a coalescing setter; logind's
/// actions as async methods; `stay_awake` outside any feed, held until written false.
class PowerService final : public Service {
public:
    [[nodiscard]] static std::shared_ptr<PowerService> make(core::Scheduler& scheduler,
                                                            std::shared_ptr<Backend> backend);

    /// Swaps the backend: tests fake the daemons with it.
    void use_backend(std::shared_ptr<Backend> backend);

    [[nodiscard]] std::shared_ptr<Published> published() const override {
        return backed_->published();
    }
    [[nodiscard]] std::shared_ptr<Feeds> feeds() const override { return backed_->feeds(); }
    [[nodiscard]] core::Task<contract::Value>
    call_async(std::string method, contract::ValueArray args, std::stop_token stop) override;
    void write(std::optional<std::string_view> list, const contract::Value& id,
               std::string_view field, const contract::Value& value) override;

private:
    PowerService() = default;

    void write_stay_awake(const contract::Value& value);
    void write_profile(const contract::Value& value);

    std::shared_ptr<Backed<Snapshot, bool>> backed_;
    std::shared_ptr<Backend> backend_;
    std::shared_ptr<Setter> setter_;
};

/// The registry's entry for the real service, over the system bus.
[[nodiscard]] ServiceSpec spec(core::Scheduler& scheduler);

} // namespace lunebar::services::power
