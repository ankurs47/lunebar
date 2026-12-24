#include "lunebar/services/battery/convert.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar::services::battery;

namespace {

template <typename T> Glib::VariantBase of(const T& value) {
    return Glib::Variant<T>::create(value);
}

Properties laptop(std::uint32_t state, double rate) {
    return {{"Type", of(std::uint32_t{2})},
            {"IsPresent", of(true)},
            {"Percentage", of(54.0)},
            {"State", of(state)},
            {"TimeToEmpty", of(std::int64_t{7800})},
            {"TimeToFull", of(std::int64_t{0})},
            {"EnergyRate", of(rate)},
            {"Model", of(Glib::ustring())},
            {"IconName", of(Glib::ustring("battery-good-symbolic"))}};
}

} // namespace

TEST_CASE("UPower's numbers are named and its zeros are unknown", "[services][battery]") {
    const auto device = device_of("/bat", laptop(2, 9.5));
    REQUIRE(device);
    CHECK(device->kind == "battery");
    CHECK(device->state == "discharging");
    CHECK(device->present);
    CHECK(device->percent == 54.0);
    CHECK(device->time_to_empty == 7800.0);
    CHECK(device->rate == 9.5);
    CHECK_FALSE(device->time_to_full);
    CHECK_FALSE(device->name); // an empty model is unknown
    CHECK(device->icon == "battery-good-symbolic");
}

TEST_CASE("a zero rate is unknown only while charging or discharging", "[services][battery]") {
    CHECK_FALSE(device_of("/bat", laptop(1, 0.0))->rate);
    CHECK(device_of("/bat", laptop(4, 0.0))->rate == 0.0); // full draws nothing
    CHECK(device_of("/bat", laptop(5, 0.0))->state == "not_charging");
}

TEST_CASE("no properties is no device, and odd numbers are unknown", "[services][battery]") {
    CHECK_FALSE(device_of("/x", {}));
    const auto odd =
        device_of("/x", {{"Type", of(std::uint32_t{99})}, {"State", of(std::uint32_t{42})}});
    REQUIRE(odd);
    CHECK(odd->kind == "unknown");
    CHECK(odd->state == "unknown");
    CHECK_FALSE(odd->percent);
}

TEST_CASE("a property of the wrong type is left out", "[services][battery]") {
    const auto device =
        device_of("/x", {{"Type", of(std::uint32_t{2})}, {"Percentage", of(std::int32_t{5})}});
    REQUIRE(device);
    CHECK_FALSE(device->percent);
}
