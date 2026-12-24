#pragma once

#include "lunebar/core/process.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/services/brightness/snapshot.hpp"
#include "lunebar/services/registry.hpp"
#include "lunebar/services/service.hpp"
#include "lunebar/services/setter.hpp"
#include "lunebar/services/source.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace lunebar::services::brightness {

/// `svc.brightness`: backlights and DDC/CI monitors in one `levels` feed, `level` as a shortcut
/// for the first display (the backlight, else the first monitor), and a `live` hold for fast
/// DDC/CI reads while a slider shows. Writes coalesce per display and never go below `min`.
class BrightnessService final : public Service {
public:
    static constexpr std::uint32_t kDefaultMin = 1;

    [[nodiscard]] static std::shared_ptr<BrightnessService> make(core::Scheduler& scheduler,
                                                                 std::shared_ptr<Backend> backend);

    /// Swaps the backend: tests fake the displays with it.
    void use_backend(std::shared_ptr<Backend> backend);

    [[nodiscard]] std::shared_ptr<Published> published() const override {
        return backed_->published();
    }
    [[nodiscard]] std::shared_ptr<Feeds> feeds() const override { return backed_->feeds(); }
    void write(std::optional<std::string_view> list, const contract::Value& id,
               std::string_view field, const contract::Value& value) override;
    [[nodiscard]] std::expected<void, std::string>
    set_option(std::string_view name, const contract::Value& value) override;
    void reset_option(std::string_view name) override;

    /// Checks `services.brightness.<name>` without a service.
    [[nodiscard]] static std::expected<void, std::string>
    check_option(std::string_view name, const contract::Value& value);

private:
    BrightnessService() = default;

    void use_ddc(bool on);
    [[nodiscard]] std::optional<Display> target(std::optional<std::string_view> list,
                                                const contract::Value& id) const;

    std::shared_ptr<Backed<Snapshot, Follow>> backed_;
    std::shared_ptr<Backend> backend_;
    std::shared_ptr<Setter> setter_;
    std::uint32_t min_ = kDefaultMin;
    bool ddc_ = true;
};

/// The registry's entry for the real service: logind on the system bus sets backlights, and
/// monitors are driven through `ddcutil` on `executor`.
[[nodiscard]] ServiceSpec spec(core::Scheduler& scheduler, core::ProcessExecutor& executor);

} // namespace lunebar::services::brightness
