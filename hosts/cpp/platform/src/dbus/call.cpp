#include "lunebar/platform/dbus/call.hpp"

#include "lunebar/platform/gio_call.hpp"

#include <gio/gio.h>

namespace lunebar::platform::dbus {

namespace {

using Container = Glib::VariantContainerBase;

constexpr int kTimeoutMs = static_cast<int>(kTimeout.count());

Gio::DBus::CallFlags flags_of(CallMode mode) {
    switch (mode) {
    case CallMode::Starting:
        return Gio::DBus::CallFlags::NONE;
    case CallMode::Interactive:
        return Gio::DBus::CallFlags::NO_AUTO_START |
               Gio::DBus::CallFlags::ALLOW_INTERACTIVE_AUTHORIZATION;
    case CallMode::NoAutoStart:
        break;
    }
    return Gio::DBus::CallFlags::NO_AUTO_START;
}

// The remote error without the `GDBus.Error:org.x.Name:` prefix, as the people who wrote the
// service wrote it.
template <typename Finish> auto readable(const Finish& finish) {
    return [finish](const Glib::RefPtr<Gio::AsyncResult>& result) {
        try {
            return finish(result);
        } catch (Glib::Error& failure) {
            g_dbus_error_strip_remote_error(failure.gobj());
            throw;
        }
    };
}

} // namespace

core::Task<Container> call(core::Scheduler& scheduler, Connection connection, Object at,
                           std::string method, Container params, CallMode mode,
                           std::stop_token stop) {
    const std::string name(at.name);
    const std::string path(at.path);
    const std::string iface(at.iface);
    const auto flags = flags_of(mode);
    co_return co_await gio_call(
        scheduler, kTimeout, std::move(stop),
        [connection, name, path, iface, method, params,
         flags](const Gio::SlotAsyncReady& slot, const Glib::RefPtr<Gio::Cancellable>& cancel) {
            connection->call(path, iface, method, params, slot, cancel, name, kTimeoutMs, flags);
        },
        readable([connection](const Glib::RefPtr<Gio::AsyncResult>& result) {
            return connection->call_finish(result);
        }));
}

core::Task<Container> call_on(core::Scheduler& scheduler, Proxy proxy, std::string method,
                              Container params, std::stop_token stop) {
    const std::string name = proxy->get_name();
    const std::string path = proxy->get_object_path();
    const std::string iface = proxy->get_interface_name();
    co_return co_await call(scheduler, proxy->get_connection(),
                            {.name = name, .path = path, .iface = iface}, std::move(method),
                            std::move(params), CallMode::NoAutoStart, std::move(stop));
}

core::Task<Proxy> make_proxy(core::Scheduler& scheduler, Connection connection, Object at,
                             Gio::DBus::ProxyFlags extra, std::chrono::milliseconds limit,
                             std::stop_token stop) {
    const std::string name(at.name);
    const std::string path(at.path);
    const std::string iface(at.iface);
    const auto flags = extra | Gio::DBus::ProxyFlags::DO_NOT_AUTO_START;
    try {
        auto proxy = co_await gio_call(
            scheduler, limit, std::move(stop),
            [connection, name, path, iface, flags](const Gio::SlotAsyncReady& slot,
                                                   const Glib::RefPtr<Gio::Cancellable>& cancel) {
                Gio::DBus::Proxy::create(connection, name, path, iface, slot, cancel, {}, flags);
            },
            [](const Glib::RefPtr<Gio::AsyncResult>& result) {
                return Gio::DBus::Proxy::create_finish(result);
            });
        proxy->set_default_timeout(kTimeoutMs);
        co_return proxy;
    } catch (const core::Error& error) {
        if (error.kind() == core::ErrorKind::TimedOut) {
            throw core::Error::timed_out("no answer from " + name);
        }
        throw;
    }
}

core::Task<Proxy> make_proxy(core::Scheduler& scheduler, Bus bus, Object at, std::stop_token stop) {
    auto connection = co_await bus.connect(scheduler, stop);
    co_return co_await make_proxy(scheduler, std::move(connection), at, Gio::DBus::ProxyFlags::NONE,
                                  kTimeout, std::move(stop));
}

Glib::VariantBase cached_property(const Proxy& proxy, const std::string& name) {
    Glib::VariantBase value;
    proxy->get_cached_property(value, name);
    while (value && value.get_type_string() == "v") {
        value = Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::VariantBase>>(value).get();
    }
    return value;
}

} // namespace lunebar::platform::dbus
