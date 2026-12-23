#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/services/feeds.hpp"
#include "lunebar/services/published.hpp"
#include "lunebar/services/registry.hpp"
#include "lunebar/services/service.hpp"
#include "lunebar/services/source.hpp"
#include "lunebar/services/tray/backend.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace lunebar::services::tray {

/// `svc.tray`: the StatusNotifierItems and their menus. Always on from the first access (apps
/// registered with the host would lose their items if it stopped): its one feed is held for good.
/// That first access is what makes the bar a host, which apps take as a tray being shown, so
/// nothing touches it before a widget reads it. Activating and reading a menu are async: an app
/// may have no primary action, and a menu may have to be filled first.
class TrayService final : public Service {
public:
    [[nodiscard]] static std::shared_ptr<TrayService> make(core::Scheduler& scheduler,
                                                           std::shared_ptr<Backend> backend);
    /// Swaps the backend: tests fake the apps with it.
    void use_backend(std::shared_ptr<Backend> backend);

    [[nodiscard]] std::shared_ptr<Published> published() const override {
        return backed_->published();
    }
    [[nodiscard]] std::shared_ptr<Feeds> feeds() const override { return backed_->feeds(); }
    contract::Value call(std::string_view method, std::span<const contract::Value> args) override;
    [[nodiscard]] core::Task<contract::Value>
    call_async(std::string method, contract::ValueArray args, std::stop_token stop) override;

private:
    explicit TrayService(core::Scheduler& scheduler) : scheduler_(scheduler) {}

    core::Scheduler& scheduler_;
    std::shared_ptr<Backed<Snapshot, Follow>> backed_;
    std::shared_ptr<Backend> backend_;
    /// What the sync methods sent that is still on its way.
    core::TaskScope requests_;
    /// The `tray` feed, held for good.
    std::optional<Lease> always_on_;
};

/// The registry's entry for the real service, over the session bus. `in_theme` says whether the
/// icon theme has a name; it runs on the main thread.
[[nodiscard]] ServiceSpec spec(core::Scheduler& scheduler, core::ThreadPool& pool,
                               std::function<bool(const std::string& name)> in_theme);

} // namespace lunebar::services::tray
