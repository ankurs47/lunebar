#include "lunebar/core/environment.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>

using namespace lunebar::core;

TEST_CASE("the process environment has what is set and nothing else", "[core][environment]") {
    const auto environment = process_environment();
    setenv("LUNEBAR_TEST_VARIABLE", "kept", 1);
    CHECK(environment("LUNEBAR_TEST_VARIABLE") == "kept");
    setenv("LUNEBAR_TEST_VARIABLE", "", 1);
    CHECK(environment("LUNEBAR_TEST_VARIABLE") == "");
    unsetenv("LUNEBAR_TEST_VARIABLE");
    CHECK_FALSE(environment("LUNEBAR_TEST_VARIABLE"));
}
