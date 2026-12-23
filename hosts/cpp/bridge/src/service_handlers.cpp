#include "service_handlers.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/options.hpp"
#include "lunebar/services/registry.hpp"

#include <format>

namespace lunebar::bridge {

using contract::HostError;
using contract::Value;

namespace {

/// A reader's hold on a feed: freeing the handle releases it.
class LeaseResource final : public contract::Resource {
public:
    explicit LeaseResource(services::Lease lease) noexcept : lease_(std::move(lease)) {}

    [[nodiscard]] std::string_view kind() const noexcept override { return "leases"; }

private:
    services::Lease lease_;
};

/// A runtime's subscription to a service's updates: freeing the handle unsubscribes.
class SubscriptionResource final : public contract::Resource {
public:
    explicit SubscriptionResource(services::Subscription subscription) noexcept
        : subscription_(std::move(subscription)) {}

    [[nodiscard]] std::string_view kind() const noexcept override { return "subscriptions"; }

private:
    services::Subscription subscription_;
};

} // namespace

std::shared_ptr<services::Service> ServiceHandlers::service(const std::string& name) const {
    auto found = bridge_.services().get(name);
    if (!found) {
        throw HostError::invalid(std::format("no service '{}'", name));
    }
    return found;
}

std::shared_ptr<services::Feeds> ServiceHandlers::feeds(const std::string& name) const {
    auto found = service(name)->feeds();
    if (!found) {
        throw HostError::invalid(std::format("'{}' is always on; it has no feeds", name));
    }
    return found;
}

Value ServiceHandlers::service_state(std::string name) {
    const auto published = service(name)->published();
    return Value::object(
        {{"values", published->values()}, {"ready", Value(published->is_ready())}});
}

std::unique_ptr<contract::Resource>
ServiceHandlers::service_open(std::string name, contract::bindings::EventEmitter events) {
    // The subscriber is copied into the published values' list, and an emitter is not copyable.
    auto emitter = std::make_shared<contract::bindings::EventEmitter>(std::move(events));
    return std::make_unique<SubscriptionResource>(service(name)->published()->subscribe(
        [emitter](const Value& update) { emitter->emit("update", update); }));
}

Value ServiceHandlers::service_call(std::string name, std::string method,
                                    std::span<const Value> args) {
    const auto found = service(name);
    try {
        return found->call(method, args);
    } catch (const HostError& error) {
        throw services::for_config(error);
    }
}

core::Task<Value> ServiceHandlers::service_call_async(std::string name, std::string method,
                                                      contract::ValueArray args,
                                                      std::stop_token stop) {
    const auto found = service(name);
    try {
        co_return co_await found->call_async(std::move(method), std::move(args), std::move(stop));
    } catch (const HostError& error) {
        throw services::for_config(error);
    }
}

Value ServiceHandlers::service_acquire(std::string name, std::string feed) {
    bridge_.require_running("service_acquire");
    auto lease = feeds(name)->acquire(feed);
    if (!lease) {
        throw HostError::invalid(std::format("no feed '{}'", feed));
    }
    return {static_cast<std::int64_t>(
        bridge_.handles().insert(std::make_unique<LeaseResource>(*std::move(lease))))};
}

Value ServiceHandlers::service_touch(std::string name, std::string feed) {
    feeds(name)->touch(feed);
    return {};
}

Value ServiceHandlers::service_write(std::string name, std::optional<std::string> list,
                                     const Value& id, std::string field, const Value& value) {
    const auto found = service(name);
    try {
        found->write(list ? std::optional<std::string_view>(*list) : std::nullopt, id, field,
                     value);
    } catch (const HostError& error) {
        throw services::for_config(error);
    }
    return {};
}

Value ServiceHandlers::service_configure(std::optional<std::string> name, const Value& options) {
    auto& registry = bridge_.services();
    const auto configured =
        name ? registry.configure(*name, options) : registry.configure_all(options);
    if (!configured) {
        throw HostError::usage(configured.error());
    }
    return {};
}

Value ServiceHandlers::caps() {
    return bridge_.services().caps().to_value();
}

} // namespace lunebar::bridge
