#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/introspection.hpp"
#include "lunebar/platform/dbus/variant.hpp"
#include "lunebar/platform/dbus/watched_proxy.hpp"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::platform::dbus {

/// A proxy that speaks JSON: what `bar.dbus.proxy` is. It tells the properties each time they
/// change and every signal, and calls and writes check their arguments against the interface's own
/// introspection, which is read once.
class JsonProxy {
public:
    using OnProperties = std::function<void(const Json& all)>;
    using OnSignal = std::function<void(std::string_view name, const Json& arguments)>;

    /// "no answer from <name>" after ten seconds; an unowned name is open too, with no properties
    /// until it has an owner.
    [[nodiscard]] static core::Task<std::unique_ptr<JsonProxy>>
    open(core::Scheduler& scheduler, Connection connection, Object at, OnProperties on_properties,
         OnSignal on_signal, std::stop_token stop);

    /// Every cached property, by name.
    [[nodiscard]] Json properties() const;

    /// The reply's values. The task keeps what it needs, so it may outlive this proxy.
    [[nodiscard]] core::Task<std::vector<Json>> call(core::Scheduler& scheduler, std::string method,
                                                     std::vector<Json> args,
                                                     std::stop_token stop) const;

    /// Writes a property the interface declares writable, from the type it declares.
    [[nodiscard]] core::Task<void> set(core::Scheduler& scheduler, std::string property, Json value,
                                       std::stop_token stop) const;

private:
    struct Known;

    explicit JsonProxy(WatchedProxy watched);

    // Lazy coroutines, so what they use is passed by value: a call outlives its caller's frame.
    [[nodiscard]] static core::Task<std::shared_ptr<const Interface>>
    introspected(core::Scheduler* scheduler, Proxy proxy, std::shared_ptr<Known> known,
                 std::stop_token stop);
    [[nodiscard]] static core::Task<std::vector<Json>>
    call_method(core::Scheduler* scheduler, Proxy proxy, std::shared_ptr<Known> known,
                std::string method, std::vector<Json> args, std::stop_token stop);
    [[nodiscard]] static core::Task<void> set_property_of(core::Scheduler* scheduler, Proxy proxy,
                                                          std::shared_ptr<Known> known,
                                                          std::string property, Json value,
                                                          std::stop_token stop);

    WatchedProxy watched_;
    std::shared_ptr<Known> known_;
};

} // namespace lunebar::platform::dbus
