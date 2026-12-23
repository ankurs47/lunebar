#include "dbus_handlers.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/pick/pick.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/json_proxy.hpp"
#include "lunebar/platform/dbus/names.hpp"
#include "lunebar/platform/dbus/objects.hpp"

#include <format>

namespace lunebar::bridge {

using contract::HostError;
using contract::Value;
using contract::bindings::EventEmitter;
using platform::dbus::Json;

namespace {

/// A subscription's emitter, shared by what reports into it.
using Events = std::shared_ptr<EventEmitter>;

Json parsed(const std::string& text) {
    auto json = Json::parse(text, nullptr, false);
    if (json.is_discarded()) {
        throw HostError::invalid("not JSON");
    }
    return json;
}

platform::dbus::Bus bus_named(Bridge& bridge, const std::string& name) {
    auto bus = bridge.buses().bus(name);
    if (!bus) {
        throw HostError::invalid(bus.error());
    }
    return *std::move(bus);
}

/// Why an open ended: nothing for a handle that was freed, an `err` for the rest.
void report_open_failure(const Events& events, const core::Error& error) {
    if (error.kind() != core::ErrorKind::Cancelled) {
        events->emit("err", contract::error_to_value(HostError::from_core(error)));
    }
}

/// A handle that opens in the background: its coroutines end with it.
class OpeningResource : public contract::Resource {
public:
    [[nodiscard]] std::string_view kind() const noexcept final { return "dbus"; }

protected:
    explicit OpeningResource(core::Scheduler& scheduler) : scheduler_(scheduler) {}

    // A report from a child may free this handle, and a scope must not be destroyed from inside
    // its own child: it goes on the next turn of the main loop.
    ~OpeningResource() override {
        scope_->request_stop();
        scheduler_.post([scope = std::move(scope_)] {});
    }

    std::unique_ptr<core::TaskScope> scope_ = std::make_unique<core::TaskScope>();

private:
    core::Scheduler& scheduler_;
};

struct ProxyState {
    std::unique_ptr<platform::dbus::JsonProxy> proxy;
};

core::Task<void> open_proxy(std::stop_token stop, std::weak_ptr<ProxyState> weak,
                            core::Scheduler* scheduler, platform::dbus::Bus bus,
                            platform::dbus::Object at, Events events) {
    try {
        auto connection = co_await bus.connect(*scheduler, stop);
        auto proxy = co_await platform::dbus::JsonProxy::open(
            *scheduler, std::move(connection), std::move(at),
            [events](const Json& all) { events->emit("properties", Value::json(all.dump())); },
            [events](std::string_view name, const Json& arguments) {
                events->emit("signal", Value::json(Json::array({name, arguments}).dump()));
            },
            stop);
        std::string properties;
        if (const auto state = weak.lock()) {
            state->proxy = std::move(proxy);
            properties = state->proxy->properties().dump();
        } else {
            co_return;
        }
        // Each report may free the handle: nothing is held across it, and `ready` is dropped for
        // a handle that was freed by the one before.
        events->emit("properties", Value::json(std::move(properties)));
        if (!weak.expired()) {
            events->emit("ready", Value());
        }
    } catch (const core::Error& error) {
        report_open_failure(events, error);
    }
}

/// A `dbus_proxy`: freeing it closes the proxy, and calls made on it are left to finish.
class ProxyResource final : public OpeningResource {
public:
    ProxyResource(core::Scheduler& scheduler, platform::dbus::Bus bus, platform::dbus::Object at,
                  Events events)
        : OpeningResource(scheduler) {
        scope_->spawn(open_proxy, std::weak_ptr<ProxyState>(state_), &scheduler, std::move(bus),
                      std::move(at), std::move(events));
    }

    /// None until the proxy has opened.
    [[nodiscard]] const platform::dbus::JsonProxy* proxy() const noexcept {
        return state_->proxy.get();
    }

private:
    std::shared_ptr<ProxyState> state_ = std::make_shared<ProxyState>();
};

/// A `dbus_watch_name`.
class NameWatchResource final : public contract::Resource {
public:
    NameWatchResource(core::Scheduler& scheduler, const platform::dbus::Bus& bus, std::string name,
                      const Events& events)
        : watch_(platform::dbus::NameWatch::on_bus(
              scheduler, bus, std::move(name), [events](std::optional<std::string_view> owner) {
                  events->emit("owner", Value(owner.has_value()));
              })) {
        // After the call that made it returns, as every handle's `ready` is.
        scheduler.post([weak = std::weak_ptr<bool>(alive_), events] {
            if (weak.lock()) {
                events->emit("ready", Value());
            }
        });
    }

    [[nodiscard]] std::string_view kind() const noexcept override { return "dbus"; }

private:
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    platform::dbus::NameWatch watch_;
};

struct ObjectsState {
    std::unique_ptr<platform::dbus::Objects> objects;
    std::optional<std::string> program;
    Events events;
    core::Scheduler* scheduler = nullptr;
    core::ThreadPool* pool = nullptr;
    /// Which tree is the latest: a pick that finishes after a newer tree was told is dropped.
    std::uint64_t latest = 0;
};

void report_tree(const Events& events, std::expected<std::string, pick::Failure> picked) {
    if (picked) {
        events->emit("tree", Value::json(std::move(*picked)));
    } else {
        events->emit("failed", contract::error_to_value(HostError::pick(picked.error().message)));
    }
}

core::Task<void> pick_tree(std::stop_token stop, std::weak_ptr<ObjectsState> weak,
                           std::uint64_t number, Json tree) {
    core::ThreadPool* pool = nullptr;
    core::Scheduler* scheduler = nullptr;
    std::string program;
    Events events;
    if (const auto state = weak.lock()) {
        pool = state->pool;
        scheduler = state->scheduler;
        program = *state->program;
        events = state->events;
    } else {
        co_return;
    }
    auto picked = co_await pool->run(*scheduler, std::move(stop), [program, text = tree.dump()] {
        return pick::apply(program, text);
    });
    if (const auto again = weak.lock(); again && again->latest == number) {
        report_tree(events, std::move(picked));
    }
}

core::Task<void> open_objects(std::stop_token stop, std::weak_ptr<ObjectsState> weak,
                              core::TaskScope* scope, platform::dbus::Bus bus, std::string name,
                              std::string path) {
    Events events;
    core::Scheduler* scheduler = nullptr;
    // Not held past this: a report may free the handle, and `weak` must then show it.
    if (const auto state = weak.lock()) {
        events = state->events;
        scheduler = state->scheduler;
    } else {
        co_return;
    }
    try {
        auto connection = co_await bus.connect(*scheduler, stop);
        // Told of a tree: without a program at once, with one once it has run on the pool.
        const auto tell = [weak, scope](const Json& tree) {
            const auto now = weak.lock();
            if (!now) {
                return;
            }
            const auto number = ++now->latest;
            if (now->program) {
                scope->spawn(pick_tree, weak, number, tree);
            } else {
                now->events->emit("tree", Value::json(tree.dump()));
            }
        };
        auto objects = co_await platform::dbus::Objects::open(
            *scheduler, std::move(connection), std::move(name), std::move(path), tell, stop);
        Json tree;
        if (const auto again = weak.lock()) {
            again->objects = std::move(objects);
            tree = again->objects->tree();
        } else {
            co_return;
        }
        tell(tree);
        if (!weak.expired()) {
            events->emit("ready", Value());
        }
    } catch (const core::Error& error) {
        report_open_failure(events, error);
    }
}

/// A `dbus_objects`.
class ObjectsResource final : public OpeningResource {
public:
    ObjectsResource(Bridge& bridge, platform::dbus::Bus bus, std::string name, std::string path,
                    std::optional<std::string> program, Events events)
        : OpeningResource(bridge.scheduler()) {
        state_->program = std::move(program);
        state_->events = std::move(events);
        state_->scheduler = &bridge.scheduler();
        state_->pool = &bridge.pool();
        scope_->spawn(open_objects, std::weak_ptr<ObjectsState>(state_), scope_.get(),
                      std::move(bus), std::move(name), std::move(path));
    }

private:
    std::shared_ptr<ObjectsState> state_ = std::make_shared<ObjectsState>();
};

const platform::dbus::JsonProxy& open_proxy_of(Bridge& bridge, std::uint32_t id) {
    const auto* const resource = bridge.handles().get_as<ProxyResource>(id);
    const auto* const proxy = resource != nullptr ? resource->proxy() : nullptr;
    if (proxy == nullptr) {
        throw HostError::failed("the proxy is closed");
    }
    return *proxy;
}

} // namespace

core::Task<Value> DbusHandlers::dbus_call(std::uint32_t proxy, std::string method, std::string args,
                                          std::stop_token stop) {
    auto values = parsed(args);
    if (!values.is_array()) {
        throw HostError::invalid("the arguments as a list");
    }
    auto calling = open_proxy_of(bridge_, proxy)
                       .call(bridge_.scheduler(), std::move(method),
                             values.get<std::vector<Json>>(), std::move(stop));
    const auto reply = co_await std::move(calling);
    co_return Value::json(Json(reply).dump());
}

core::Task<Value> DbusHandlers::dbus_set(std::uint32_t proxy, std::string property,
                                         std::string value, std::stop_token stop) {
    auto setting =
        open_proxy_of(bridge_, proxy)
            .set(bridge_.scheduler(), std::move(property), parsed(value), std::move(stop));
    co_await std::move(setting);
    co_return Value();
}

std::unique_ptr<contract::Resource> DbusHandlers::dbus_proxy(std::string bus, std::string name,
                                                             std::string path, std::string iface,
                                                             EventEmitter events) {
    bridge_.require_running("dbus_proxy");
    auto where = bus_named(bridge_, bus);
    return std::make_unique<ProxyResource>(bridge_.scheduler(), std::move(where),
                                           platform::dbus::Object{.name = std::move(name),
                                                                  .path = std::move(path),
                                                                  .iface = std::move(iface)},
                                           std::make_shared<EventEmitter>(std::move(events)));
}

std::unique_ptr<contract::Resource> DbusHandlers::dbus_watch_name(std::string bus, std::string name,
                                                                  EventEmitter events) {
    bridge_.require_running("dbus_watch_name");
    return std::make_unique<NameWatchResource>(bridge_.scheduler(), bus_named(bridge_, bus),
                                               std::move(name),
                                               std::make_shared<EventEmitter>(std::move(events)));
}

std::unique_ptr<contract::Resource> DbusHandlers::dbus_objects(std::string bus, std::string name,
                                                               std::string path,
                                                               std::optional<std::string> pick,
                                                               EventEmitter events) {
    bridge_.require_running("dbus_objects");
    return std::make_unique<ObjectsResource>(bridge_, bus_named(bridge_, bus), std::move(name),
                                             std::move(path), std::move(pick),
                                             std::make_shared<EventEmitter>(std::move(events)));
}

} // namespace lunebar::bridge
