#include "lunebar/services/caps.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar::services;

TEST_CASE("a capability is found by the name bar.caps uses", "[services][caps]") {
    for (const Cap cap : kAllCaps) {
        CHECK(cap_named(name_of(cap)) == cap);
    }
    CHECK_FALSE(cap_named("teleport"));
}

TEST_CASE("nothing holds until a backend says so", "[services][caps]") {
    Caps caps;
    for (const Cap cap : kAllCaps) {
        CHECK_FALSE(caps.has(cap));
    }
    caps = caps.with(Cap::Windows).with(Cap::Quit);
    CHECK(caps.has(Cap::Windows));
    CHECK(caps.has(Cap::Quit));
    CHECK_FALSE(caps.has(Cap::Blur));
    CHECK_FALSE(caps.without(Cap::Windows).has(Cap::Windows));
}

TEST_CASE("caps are every capability by name", "[services][caps]") {
    const auto value = Caps().with(Cap::EntryKeys).to_value();
    REQUIRE(value.as_object() != nullptr);
    CHECK(value.as_object()->size() == kAllCaps.size());
    CHECK(value.get("entry_keys") == lunebar::contract::Value(true));
    CHECK(value.get("blur") == lunebar::contract::Value(false));
}
