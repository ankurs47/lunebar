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

TEST_CASE("a parse error does not quote the whole input", "[pick]") {
    const std::string big = "{\"k\": " + std::string(100'000, 'x');
    const auto failure = apply(".", big).error().message;
    CHECK_THAT(failure, StartsWith("not JSON"));
    CHECK(failure.size() < 1000);
    CHECK_THAT(failure, !ContainsSubstring("xxxxxxxxxx"));
}

TEST_CASE("a program that halts is an error, not output", "[pick]") {
    CHECK_FALSE(apply(R"("boom" | halt_error(5))", "{}"));
    // The first output must not come back as if the stream had ended cleanly.
    CHECK_FALSE(apply(R"(1, ("boom" | halt_error(5)))", "{}"));
    // And a program that stopped early leaves the next run of it correct.
    CHECK(apply(".n", R"({"n":7})").value() == "7");
    CHECK_FALSE(apply(".[]", "[1,2]"));
    CHECK(apply(".[]", "[1]").value() == "1");
}

TEST_CASE("a program with a NUL is refused", "[pick]") {
    const std::string program("1\0 | 2", 6);
    CHECK_THAT(apply(program, "{}").error().message, StartsWith("syntax error"));
}

TEST_CASE("a program that failed runs again, and each thread has its own", "[pick]") {
    CHECK_FALSE(apply(".a.b", "[1]"));
    CHECK(apply(".a.b", R"({"a":{"b":3}})").value() == "3");
    std::string seen;
    std::jthread other([&seen] { seen = apply(".a.b", R"({"a":{"b":4}})").value(); });
    other.join();
    CHECK(seen == "4");
}
