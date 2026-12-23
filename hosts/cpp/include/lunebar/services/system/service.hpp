#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/services/registry.hpp"
#include "lunebar/services/service.hpp"
#include "lunebar/services/source.hpp"
#include "lunebar/services/system/snapshot.hpp"

#include <chrono>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace lunebar::services::system {

/// `svc.system`: the machine's load. `totals` is what a bar shows (CPU, memory, swap, load,
/// uptime, the CPU history), `details` what a dropdown adds (cores, clock, disks), and `processes`
/// the busiest, scanned only while read. Memory and swap are live records.
class SystemService final : public Service {
public:
    [[nodiscard]] static std::shared_ptr<SystemService> make(core::Scheduler& scheduler,
                                                             std::shared_ptr<Backend> backend);

    /// Swaps the backend: tests fake the readings with it.
    void use_backend(std::shared_ptr<Backend> backend);

    [[nodiscard]] std::shared_ptr<Published> published() const override {
        return backed_->published();
    }
    [[nodiscard]] std::shared_ptr<Feeds> feeds() const override { return backed_->feeds(); }
    [[nodiscard]] std::expected<void, std::string>
    set_option(std::string_view name, const contract::Value& value) override;
    void reset_option(std::string_view name) override;

    /// Checks `services.system.<name>` without a service.
    [[nodiscard]] static std::expected<void, std::string>
    check_option(std::string_view name, const contract::Value& value);

private:
    using BackedSystem = Backed<Snapshot, Follow>;

    SystemService() = default;

    std::shared_ptr<BackedSystem> backed_;
    /// The same backend `backed_` reads, as the interface that takes an interval.
    std::shared_ptr<Backend> backend_;
    /// `services.system.interval`, told to each backend; none until set.
    std::optional<std::chrono::milliseconds> set_;
    /// What's read by: `set_`, else the default. Published, so a history can name its span.
    std::shared_ptr<std::chrono::milliseconds> interval_ =
        std::make_shared<std::chrono::milliseconds>(kDefaultInterval);
};

/// The registry's entry for the real service: made when first asked for, reading on `pool`.
[[nodiscard]] ServiceSpec spec(core::Scheduler& scheduler, core::ThreadPool& pool);

} // namespace lunebar::services::system
