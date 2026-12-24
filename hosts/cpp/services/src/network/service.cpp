#include "lunebar/services/network/service.hpp"

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/arguments.hpp"
#include "lunebar/services/network/networkmanager.hpp"

#include "values.hpp"

#include <format>

namespace lunebar::services::network {

using contract::HostError;
using contract::Value;

namespace {

Follow follow_of(const Feeds& feeds) {
    return {.state = feeds.running("state"),
            .networks = feeds.running("networks"),
            .rates = feeds.running("rates")};
}

// An async method's request, and the feed whose confirmation it needs.
struct Call {
    Request request;
    std::string_view feed;
    // What an error names the method as: `join` rather than `join_network`.
    std::string_view action;
};

std::optional<std::string> password_of(std::span<const Value> args) {
    const auto password = args.size() > 1 ? args[1].get("password").as_str() : std::nullopt;
    return password ? std::optional(std::string(*password)) : std::nullopt;
}

Call call_of(std::string_view method, std::span<const Value> args) {
    const auto id = [&](std::size_t at) { return id_argument("network", method, args, at); };
    if (method == "scan") {
        return {Request::scan(), "networks", "scan"};
    }
    if (method == "join_network") {
        return {Request::join(id(0), password_of(args)), "networks", "join"};
    }
    if (method == "forget_network") {
        return {Request::forget(id(0)), "networks", "forget"};
    }
    if (method == "deactivate_link") {
        return {Request::deactivate(id(0)), "state", "deactivate"};
    }
    if (method == "activate_profile") {
        return {Request::activate(id(0)), "state", "activate"};
    }
    if (method == "deactivate_profile") {
        return {Request::deactivate_profile(id(0)), "state", "deactivate"};
    }
    throw HostError::invalid(std::format("network: no method '{}'", method));
}

} // namespace

std::shared_ptr<NetworkService> NetworkService::make(core::Scheduler& scheduler,
                                                     std::shared_ptr<Backend> backend) {
    const std::shared_ptr<NetworkService> service(new NetworkService(scheduler));
    service->backend_ = backend;
    service->backed_ = Backed<Snapshot, Follow>::make(
        scheduler, contract::services::tables::kNetwork, std::move(backend), follow_of, values_of);
    // Each coalesced write asks the current backend for the radio.
    service->setter_ = Setter::make(
        "network",
        [weak = std::weak_ptr(service)](const std::string&, const Value& value) -> Write {
            const auto self = weak.lock();
            return self ? self->backend_->send(Request::set_wifi(value.as_bool().value_or(true)))
                        : nothing_sent();
        });
    return service;
}

void NetworkService::use_backend(std::shared_ptr<Backend> backend) {
    backend_ = backend;
    backed_->use_backend(std::move(backend));
}

core::Task<Value> NetworkService::call_async(std::string method, contract::ValueArray args,
                                             std::stop_token stop) {
    const auto call = call_of(method, args);
    // A backend that answers at once (a fake) still answers on the next turn, so the caller can
    // drop the call before its answer.
    co_await core::sleep_for(scheduler_, std::chrono::milliseconds::zero(), stop);
    co_return co_await backed_->run_async(std::string(call.action), std::string(call.feed),
                                          backend_->send(call.request));
}

void NetworkService::write(std::optional<std::string_view> list, const Value& /*id*/,
                           std::string_view field, const Value& value) {
    if (list || field != "wifi_enabled") {
        throw HostError::invalid(std::format("network: {} isn't writable", field));
    }
    const auto on = value.as_bool();
    if (!on) {
        throw HostError::invalid("network: wifi_enabled: true or false");
    }
    backed_->feeds()->touch("state");
    setter_->write("wifi_enabled", Value(*on), Value(backend_->snapshot().wifi_enabled));
}

ServiceSpec spec(core::Scheduler& scheduler, core::ThreadPool& pool) {
    return {.name = "network",
            .options = {},
            .check = [](std::string_view, const Value&) -> std::expected<void, std::string> {
                return std::unexpected("not an option");
            },
            .lingers = true,
            .make = [&scheduler, &pool]() -> std::shared_ptr<Service> {
                return NetworkService::make(
                    scheduler,
                    NetworkManager::make(scheduler, pool, platform::dbus::Bus::system()));
            }};
}

} // namespace lunebar::services::network
