#include "lunebar/pick/pick.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <thread>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::StartsWith;
using lunebar::pick::apply;

TEST_CASE("pick reduces to one value as JSON", "[pick]") {
    const std::string rows = R"([{"id":1,"name":"a","extra":true},{"id":2,"name":"b"}])";
    CHECK(apply("[.[] | {id, name}]", rows).value() ==
          R"([{"id":1,"name":"a"},{"id":2,"name":"b"}])");
    CHECK(apply(".n + 1", R"({"n":41})").value() == "42");
    // Run again, from the cache.
    CHECK(apply(".n + 1", R"({"n":1})").value() == "2");
}

TEST_CASE("pick errors say what went wrong", "[pick]") {
    CHECK_THAT(apply("[.[] | ", "[]").error().message, StartsWith("syntax error"));
    CHECK(apply(R"(error("bad"))", "{}").error().message == "bad");
    CHECK_THAT(apply(".[]", "[1,2]").error().message, ContainsSubstring("wrap it in [ ]"));
    CHECK_THAT(apply("empty", "1").error().message, ContainsSubstring("no output"));
    CHECK_THAT(apply(".", "nope").error().message, StartsWith("not JSON"));
    CHECK_THAT(apply("nosuch", "1").error().message, ContainsSubstring("undefined"));
}

TEST_CASE("a program that failed runs again, and each thread has its own", "[pick]") {
    CHECK_FALSE(apply(".a.b", "[1]"));
    CHECK(apply(".a.b", R"({"a":{"b":3}})").value() == "3");
    std::string seen;
    std::jthread other([&seen] { seen = apply(".a.b", R"({"a":{"b":4}})").value(); });
    other.join();
    CHECK(seen == "4");
}
