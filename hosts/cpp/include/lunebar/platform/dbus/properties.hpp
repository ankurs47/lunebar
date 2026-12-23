#pragma once

#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/variant.hpp"

#include <map>
#include <string>

namespace lunebar::platform::dbus {

/// `value` with any variants around it taken off: some daemons declare a property as a variant
/// and send the value inside one more (tuned-ppd's `ActiveProfile` is `<<'balanced'>>`).
[[nodiscard]] Glib::VariantBase unboxed(Glib::VariantBase value);

/// Every cached property of the proxy, unboxed; none for a name without an owner.
[[nodiscard]] std::map<std::string, Glib::VariantBase> cached_all(const Gio::DBus::Proxy& proxy);

/// `cached_all` as a JSON object.
[[nodiscard]] Json cached_json(const Gio::DBus::Proxy& proxy);

/// Sets `property` of the proxy's interface to `value`, which has the property's own type (the
/// call boxes it in the variant `Set` takes).
[[nodiscard]] core::Task<void> set_property(core::Scheduler& scheduler, Proxy proxy,
                                            std::string property, Glib::VariantBase value,
                                            std::stop_token stop);

/// The value of `property`, unboxed, read from the daemon rather than the cache (MPRIS's
/// `Position` is never announced).
[[nodiscard]] core::Task<Glib::VariantBase>
get_property(core::Scheduler& scheduler, Proxy proxy, std::string property, std::stop_token stop);

} // namespace lunebar::platform::dbus
