#pragma once

#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/generated/host_bindings.hpp"

namespace lunebar::bridge {

/// The `services` host functions (`docs/design/api.md`, "Services in JS"): `service.js` opens a
/// service once per runtime and wraps it from its table; changes arrive on the subscription's
/// callback, and a feed runs while a lease on it is held.
class ServiceHandlers final : public contract::bindings::services::Handlers {
public:
    explicit ServiceHandlers(Bridge& bridge) noexcept : bridge_(bridge) {}

    contract::Value service_state(std::string name) override;
    contract::Value service_call(std::string name, std::string method,
                                 std::span<const contract::Value> args) override;
    contract::Value service_acquire(std::string name, std::string feed) override;
    contract::Value service_touch(std::string name, std::string feed) override;
    contract::Value service_write(std::string name, std::optional<std::string> list,
                                  const contract::Value& id, std::string field,
                                  const contract::Value& value) override;
    contract::Value service_configure(std::optional<std::string> name,
                                      const contract::Value& options) override;
    contract::Value caps() override;
    core::Task<contract::Value> service_call_async(std::string name, std::string method,
                                                   contract::ValueArray args,
                                                   std::stop_token stop) override;
    std::unique_ptr<contract::Resource>
    service_open(std::string name, contract::bindings::EventEmitter events) override;

private:
    [[nodiscard]] std::shared_ptr<services::Service> service(const std::string& name) const;
    [[nodiscard]] std::shared_ptr<services::Feeds> feeds(const std::string& name) const;

    Bridge& bridge_;
};

} // namespace lunebar::bridge
