#pragma once

#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/dbus/variant.hpp"

#include <map>
#include <optional>
#include <string>

namespace lunebar::platform::dbus {

/// `value` with any variants around it taken off: some daemons declare a property as a variant
/// and send the value inside one more (tuned-ppd's `ActiveProfile` is `<<'balanced'>>`).
[[nodiscard]] Glib::VariantBase unboxed(Glib::VariantBase value);

/// A daemon's properties by name.
using Properties = std::map<std::string, Glib::VariantBase>;

/// Every cached property of the proxy, unboxed; none for a name without an owner.
[[nodiscard]] Properties cached_all(const Gio::DBus::Proxy& proxy);

/// The property `name` as a `T`: none when it is not there or has another type.
template <typename T>
[[nodiscard]] std::optional<T> property_as(const Properties& properties, const std::string& name) {
    const auto found = properties.find(name);
    if (found == properties.end() || !found->second ||
        !found->second.is_of_type(Glib::Variant<T>::variant_type())) {
        return std::nullopt;
    }
    return Glib::VariantBase::cast_dynamic<Glib::Variant<T>>(found->second).get();
}

/// The text of the property `name`; none when it is empty too, which daemons use for "unknown".
[[nodiscard]] inline std::optional<std::string> property_text(const Properties& properties,
                                                              const std::string& name) {
    const auto found = property_as<Glib::ustring>(properties, name);
    if (!found || found->empty()) {
        return std::nullopt;
    }
    return std::string(*found);
}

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
