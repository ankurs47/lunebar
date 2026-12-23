#include "lunebar/core/reload_state.hpp"

#include <catch2/catch_test_macros.hpp>

using lunebar::core::ReloadState;

namespace {

ReloadState<int> running() {
    ReloadState<int> state;
    REQUIRE(state.start(1).has_value());
    return state;
}

} // namespace

TEST_CASE("nothing reloads before the first instance starts", "[core][reload]") {
    ReloadState<int> state;
    CHECK(state.reload(2).error() == 2);
    CHECK(state.active() == nullptr);
    CHECK(state.pending() == nullptr);
    CHECK_FALSE(state.accept());
    CHECK_FALSE(state.reject());
    CHECK(state.take_all().empty());
}

TEST_CASE("only the first instance starts from the beginning", "[core][reload]") {
    auto state = running();
    CHECK(state.start(2).error() == 2);
    CHECK(*state.active() == 1);
}

TEST_CASE("an accepted reload replaces the active instance", "[core][reload]") {
    auto state = running();
    CHECK_FALSE(state.reload(2).value());
    CHECK(*state.active() == 1);
    CHECK(*state.pending() == 2);
    const auto swapped = state.accept();
    REQUIRE(swapped);
    CHECK(swapped->first == 2);
    CHECK(swapped->second == 1);
    CHECK(*state.active() == 2);
    CHECK_FALSE(state.is_reloading());
}

TEST_CASE("a rejected reload keeps the active instance", "[core][reload]") {
    auto state = running();
    REQUIRE(state.reload(2));
    CHECK(state.reject() == 2);
    CHECK(*state.active() == 1);
    CHECK_FALSE(state.is_reloading());
}

TEST_CASE("a second reload replaces the first pending instance", "[core][reload]") {
    auto state = running();
    REQUIRE(state.reload(2));
    CHECK(state.reload(3).value() == 2);
    CHECK(*state.pending() == 3);
}

TEST_CASE("quitting takes every instance, pending first, leaving none", "[core][reload]") {
    auto state = running();
    REQUIRE(state.reload(2));
    CHECK(state.take_all() == std::vector<int>{2, 1});
    CHECK(state.active() == nullptr);
    CHECK(state.take_all().empty());
}
