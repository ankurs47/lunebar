// The two kinds of host function that report later (docs/design/host.md, "Calls that report
// later"), each registered through one function that takes the trailing ids off the arguments and
// speaks the protocol, so a handler only does its own part:
// - a request answers once, `ok` with its value or `err`;
// - a subscription returns its handle at once and reports on it; `ended` comes last.
#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/error.hpp"

#include "resources.hpp"

#include <memory>
#include <utility>

namespace lunebar::bridge {

using contract::Args;
using contract::CallbackId;
using contract::Delivery;
using contract::HandleId;
using contract::HostError;
using contract::Value;

namespace {

/// `{ name, message, reason }`, the `err` payload of a call that failed (`docs/design/host.md`).
Value error_payload(const HostError& error) {
    return Value::object({{"name", std::string(error.js_name())},
                          {"message", std::string(error.what())},
                          {"reason", error.reason()}});
}

/// The exception being handled as an `err` payload. Call only from inside a `catch` block.
Value current_error_payload(std::string_view function) {
    try {
        throw;
    } catch (const HostError& error) {
        return error_payload(error);
    } catch (...) {
        auto error = HostError::from_core(core::current_exception_as_error());
        if (error.kind() == contract::HostErrorKind::Invalid) {
            error = HostError::invalid(std::format("{}: {}", function, error.what()));
        }
        return error_payload(error);
    }
}

/// Runs `work` and hands the answer to the bridge. A frame cancelled with its handle never gets
/// here, so a freed request answers nothing.
core::Task<void> answer(std::weak_ptr<Bridge> weak, HandleId id, CallbackId callback,
                        std::string function, core::Task<Value> work) {
    Delivery delivery{callback, "ok", {}};
    try {
        delivery.payload = co_await std::move(work);
    } catch (...) {
        delivery = {callback, "err", current_error_payload(function)};
    }
    if (const auto bridge = weak.lock()) {
        bridge->retire(id);
        bridge->deliver(std::move(delivery));
    }
}

std::span<const Value> without_trailing(std::string_view name, std::span<const Value> raw,
                                        std::size_t count) {
    if (raw.size() < count) {
        throw HostError::usage(std::format("{}: expected at least {} arguments", name, count));
    }
    return raw.first(raw.size() - count);
}

} // namespace

void Registrar::register_function(std::string name, FunctionFn fn) {
    bridge_.host_->add(std::move(name), std::move(fn));
}

void Registrar::register_request(std::string name, RequestFn fn) {
    bridge_.host_->add(
        name, [bridge = &bridge_, name, fn = std::move(fn)](std::span<const Value> raw) mutable {
            return bridge->start_request(name, fn, raw);
        });
}

void Registrar::register_subscription(std::string name, SubscriptionFn fn) {
    bridge_.host_->add(
        name, [bridge = &bridge_, name, fn = std::move(fn)](std::span<const Value> raw) mutable {
            return bridge->start_subscription(name, fn, raw);
        });
}

// `name(...args, token, callback)`: the work starts under the token's stop, and its answer reaches
// the callback unless the handle is freed first.
Value Bridge::start_request(std::string_view name, RequestFn& fn, std::span<const Value> raw) {
    const auto args = without_trailing(name, raw, 2);
    const Args ids(name, raw.last(2));
    const auto token = ids.u32(0);
    const auto callback = ids.u32(1);
    auto resource = std::make_unique<TaskResource>(token_stop(token));
    auto work = fn(args, resource->scope().stop_token());
    auto& scope = resource->scope();
    const auto id = handles_.reserve();
    handles_.put(id, std::move(resource));
    scope.spawn(answer(weak_from_this(), id, callback, std::string(name), std::move(work)));
    return {};
}

// `name(...args, callback)` returns its handle at once.
Value Bridge::start_subscription(std::string_view name, SubscriptionFn& fn,
                                 std::span<const Value> raw) {
    const auto args = without_trailing(name, raw, 1);
    const auto callback = Args(name, raw.last(1)).u32(0);
    const auto id = handles_.reserve();
    contract::bindings::EventEmitter events{
        [weak = weak_from_this(), id, callback](std::string_view kind, Value payload) {
            if (const auto bridge = weak.lock()) {
                bridge->report(id, callback, kind, std::move(payload));
            }
        }};
    auto resource = fn(args, std::move(events));
    if (!resource) {
        throw HostError::failed(std::format("{}: opened nothing", name));
    }
    handles_.put(id, std::move(resource));
    return Value(id);
}

} // namespace lunebar::bridge
