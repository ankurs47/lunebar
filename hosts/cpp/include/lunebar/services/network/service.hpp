#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/services/network/snapshot.hpp"
#include "lunebar/services/registry.hpp"
#include "lunebar/services/service.hpp"
#include "lunebar/services/setter.hpp"
#include "lunebar/services/source.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace lunebar::services::network {

/// `svc.network`: the connection manager's state, links and profiles in the `state` feed, the
/// Wi-Fi networks in `networks` (scanning while read), the primary link's rates in `rates`.
/// `available` comes from the backend watching the manager's name, so it belongs to no feed. The
/// Wi-Fi radio is a writable field; scanning, joining and (de)activating are async methods whose
/// Promise settles when the manager has done it.
class NetworkService final : public Service {
public:
    [[nodiscard]] static std::shared_ptr<NetworkService> make(core::Scheduler& scheduler,
                                                              std::shared_ptr<Backend> backend);

    /// Swaps the backend: tests fake the manager with it.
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
    explicit NetworkService(core::Scheduler& scheduler) : scheduler_(scheduler) {}

    core::Scheduler& scheduler_;
    std::shared_ptr<Backed<Snapshot, Follow>> backed_;
    std::shared_ptr<Backend> backend_;
    std::shared_ptr<Setter> setter_;
};

/// The registry's entry for the real service, over NetworkManager on the system bus.
[[nodiscard]] ServiceSpec spec(core::Scheduler& scheduler, core::ThreadPool& pool);

} // namespace lunebar::services::network
