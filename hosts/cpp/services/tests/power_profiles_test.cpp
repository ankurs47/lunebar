#include "lunebar/services/power/logind.hpp"
#include "lunebar/services/power/profiles.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar::services::power;

namespace {

using Entry = std::map<Glib::ustring, Glib::VariantBase>;

Entry profile(const char* name) {
    return {{"Profile", Glib::Variant<Glib::ustring>::create(name)},
            {"Driver", Glib::Variant<Glib::ustring>::create("placeholder")}};
}

template <typename T> Glib::VariantBase of(const T& value) {
    return Glib::Variant<T>::create(value);
}

} // namespace

TEST_CASE("profiles are ordered and an empty degradation is none", "[services][power]") {
    const auto found = profiles_of(
        {{"ActiveProfile", of(Glib::ustring("balanced"))},
         {"Profiles", of(std::vector<Entry>{profile("performance"), profile("power-saver"),
                                            profile("balanced")})},
         {"PerformanceDegraded", of(Glib::ustring())}});
    CHECK(found.profile == "balanced");
    CHECK(found.profiles == std::vector<std::string>{"power-saver", "balanced", "performance"});
    CHECK_FALSE(found.degraded);
}

TEST_CASE("unknown profiles come after the known ones in the daemon's order", "[services][power]") {
    const auto found = profiles_of(
        {{"Profiles",
          of(std::vector<Entry>{profile("turbo"), profile("balanced"), profile("eco")})}});
    CHECK(found.profiles == std::vector<std::string>{"balanced", "turbo", "eco"});
}

TEST_CASE("nothing known is neutral", "[services][power]") {
    const auto found = profiles_of({});
    CHECK_FALSE(found.profile);
    CHECK(found.profiles.empty());
    CHECK_FALSE(found.degraded);
}

TEST_CASE("yes and challenge permit and the rest do not", "[services][power]") {
    CHECK(logind::permits("yes"));
    CHECK(logind::permits("challenge"));
    CHECK_FALSE(logind::permits("no"));
    CHECK_FALSE(logind::permits("na"));
    CHECK_FALSE(logind::permits(""));
}
