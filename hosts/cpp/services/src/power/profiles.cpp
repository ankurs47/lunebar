#include "lunebar/services/power/profiles.hpp"

#include "lunebar/services/power/snapshot.hpp"

#include <algorithm>
#include <map>

namespace lunebar::services::power {

namespace dbus = platform::dbus;

namespace {

using Entry = std::map<Glib::ustring, Glib::VariantBase>;

std::size_t rank(const std::string& name) {
    return static_cast<std::size_t>(std::ranges::find(kKnownProfiles, name) -
                                    kKnownProfiles.begin());
}

} // namespace

Profiles profiles_of(const dbus::Properties& properties) {
    Profiles found{.profile = dbus::property_text(properties, "ActiveProfile"),
                   .profiles = {},
                   .degraded = dbus::property_text(properties, "PerformanceDegraded")};
    for (const auto& entry : dbus::property_as<std::vector<Entry>>(properties, "Profiles")
                                 .value_or(std::vector<Entry>{})) {
        const auto name = entry.find("Profile");
        if (name != entry.end() && name->second.is_of_type(Glib::VariantType("s"))) {
            found.profiles.emplace_back(
                Glib::VariantBase::cast_dynamic<Glib::Variant<Glib::ustring>>(name->second).get());
        }
    }
    std::ranges::stable_sort(found.profiles, {}, rank);
    return found;
}

} // namespace lunebar::services::power
