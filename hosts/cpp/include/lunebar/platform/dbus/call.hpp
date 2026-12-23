#pragma once

#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/platform/dbus/bus.hpp"

#include <giomm/dbusproxy.h>
#include <glibmm/variant.h>

#include <chrono>
#include <stop_token>
#include <string>

namespace lunebar::platform::dbus {

/// Where a call or a proxy goes.
struct Object {
    // Owned: the calls are lazy coroutines that outlive the caller's temporaries.
    std::string name;
    std::string path;
    std::string iface;
};

using Proxy = Glib::RefPtr<Gio::DBus::Proxy>;

/// How a call treats the name it goes to.
enum class CallMode : unsigned char {
    /// A name without an owner is an error, not started (what a bar wants).
    NoAutoStart,
    /// A name without an owner is started, if its service file says how.
    Starting,
    /// As `NoAutoStart`, and the service may ask the user to authorize (polkit).
    Interactive,
};

/// A call's reply, or the remote error with its `GDBus.Error:` prefix stripped; `kTimeout` at most.
[[nodiscard]] core::Task<Glib::VariantContainerBase>
call(core::Scheduler& scheduler, Connection connection, Object at, std::string method,
     Glib::VariantContainerBase params, CallMode mode, std::stop_token stop);

/// A call on the proxy's own object.
[[nodiscard]] core::Task<Glib::VariantContainerBase> call_on(core::Scheduler& scheduler,
                                                             Proxy proxy, std::string method,
                                                             Glib::VariantContainerBase params,
                                                             std::stop_token stop);

/// A proxy for `at`, never starting its service. `extra` adds to the flags; `limit` is how long to
/// wait ("no answer from <name>"). An unowned name gives a proxy with no properties. The proxy
/// answers calls within `kTimeout`.
[[nodiscard]] core::Task<Proxy> make_proxy(core::Scheduler& scheduler, Connection connection,
                                           Object at, Gio::DBus::ProxyFlags extra,
                                           std::chrono::milliseconds limit, std::stop_token stop);

/// As `make_proxy`, over `bus`.
[[nodiscard]] core::Task<Proxy> make_proxy(core::Scheduler& scheduler, Bus bus, Object at,
                                           std::stop_token stop);

/// A cached property, unboxed from any `v` wrappers; none if the proxy has none by that name.
[[nodiscard]] Glib::VariantBase cached_property(const Gio::DBus::Proxy& proxy,
                                                const std::string& name);

} // namespace lunebar::platform::dbus
