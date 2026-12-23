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

TEST_CASE("a set is made of a list and united with another", "[services][caps]") {
    const Caps both{Cap::Windows, Cap::Quit};
    CHECK(both.has(Cap::Windows));
    CHECK(both.has(Cap::Quit));
    CHECK(both.united_with({Cap::Blur}) == Caps({Cap::Windows, Cap::Quit, Cap::Blur}));
    CHECK(Caps().united_with(Caps()) == Caps());
}

TEST_CASE("the capabilities not in the set come in the table's order", "[services][caps]") {
    CHECK(Caps().missing().size() == kAllCaps.size());
    const auto missing = Caps({Cap::Workspaces, Cap::Quit}).missing();
    CHECK(missing.size() == kAllCaps.size() - 2);
    CHECK(missing.front() == Cap::Windows);
    CHECK(std::ranges::find(missing, Cap::Quit) == missing.end());
}

TEST_CASE("LUNEBAR_CAPS only removes, and says what it did not understand", "[services][caps]") {
    const Caps all{Cap::Workspaces, Cap::Windows, Cap::Blur};
    const auto removed = all.restricted_by(" -windows , -blur ,");
    CHECK(removed.caps == Caps({Cap::Workspaces}));
    CHECK(removed.problems.empty());
    CHECK(all.restricted_by("").caps == all);

    const auto wrong = all.restricted_by("-teleport,windows,-workspaces");
    CHECK(wrong.caps == Caps({Cap::Windows, Cap::Blur}));
    CHECK(wrong.problems ==
          std::vector<std::string>{
              "LUNEBAR_CAPS: unknown capability teleport",
              "LUNEBAR_CAPS: windows: capabilities can only be removed (-windows)"});
}
