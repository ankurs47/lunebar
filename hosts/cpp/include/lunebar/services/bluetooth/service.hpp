#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/thread_pool.hpp"
#include "lunebar/services/bluetooth/snapshot.hpp"
#include "lunebar/services/registry.hpp"
#include "lunebar/services/service.hpp"
#include "lunebar/services/setter.hpp"
#include "lunebar/services/source.hpp"

#include <memory>
#include <string>
#include <string_view>

namespace lunebar::services::bluetooth {

/// `svc.bluetooth`: BlueZ's adapter and devices in one `devices` feed, and the `discovery` hold,
/// which scans while JS holds it. Power and a device's trust are writable fields; connecting,
/// disconnecting, pairing and forgetting are async methods on the devices, whose Promise settles
/// when BlueZ answers.
class BluetoothService final : public Service {
public:
    [[nodiscard]] static std::shared_ptr<BluetoothService> make(core::Scheduler& scheduler,
                                                                std::shared_ptr<Backend> backend);

    /// Swaps the backend: tests fake BlueZ with it.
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
    explicit BluetoothService(core::Scheduler& scheduler) : scheduler_(scheduler) {}

    core::Scheduler& scheduler_;
    std::shared_ptr<Backed<Snapshot, Follow>> backed_;
    std::shared_ptr<Backend> backend_;
    std::shared_ptr<Setter> setter_;
};

/// The registry's entry for the real service, over BlueZ on the system bus.
[[nodiscard]] ServiceSpec spec(core::Scheduler& scheduler);

} // namespace lunebar::services::bluetooth
