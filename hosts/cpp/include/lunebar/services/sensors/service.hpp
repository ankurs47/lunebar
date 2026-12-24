#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/services/registry.hpp"
#include "lunebar/services/sensors/snapshot.hpp"
#include "lunebar/services/service.hpp"
#include "lunebar/services/source.hpp"

#include <chrono>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace lunebar::services::sensors {

/// `svc.sensors`: every hwmon reading as a live item, and the CPU's temperature, picked by
/// `services.sensors.temperature` or from the known CPU drivers. No readings is `available: false`.
class SensorsService final : public Service {
public:
    [[nodiscard]] static std::shared_ptr<SensorsService> make(core::Scheduler& scheduler,
                                                              std::shared_ptr<Backend> backend);

    /// Swaps the backend: tests fake the chips with it.
    void use_backend(std::shared_ptr<Backend> backend);

    [[nodiscard]] std::shared_ptr<Published> published() const override {
        return backed_->published();
    }
    [[nodiscard]] std::shared_ptr<Feeds> feeds() const override { return backed_->feeds(); }
    [[nodiscard]] std::expected<void, std::string>
    set_option(std::string_view name, const contract::Value& value) override;
    void reset_option(std::string_view name) override;

    /// Checks `services.sensors.<name>` without a service.
    [[nodiscard]] static std::expected<void, std::string>
    check_option(std::string_view name, const contract::Value& value);

private:
    /// `services.sensors.temperature`: a chip's name and an input's label.
    using Choice = std::optional<std::pair<std::string, std::string>>;

    SensorsService() = default;

    void set_choice(Choice choice);

    std::shared_ptr<Backed<Snapshot, bool>> backed_;
    std::shared_ptr<Backend> backend_;
    std::shared_ptr<Choice> choice_ = std::make_shared<Choice>();
    /// `services.sensors.interval`, told to each backend; none until set.
    std::optional<std::chrono::milliseconds> interval_;
};

/// The registry's entry for the real service: made when first asked for, reading on `pool`.
[[nodiscard]] ServiceSpec spec(core::Scheduler& scheduler, core::ThreadPool& pool);

} // namespace lunebar::services::sensors
