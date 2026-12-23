#include "lunebar/core/lookup.hpp"

#include <catch2/catch_test_macros.hpp>

#include <map>
#include <string>
#include <vector>

using namespace lunebar::core;

TEST_CASE("push_unique appends only what is missing", "[core][lookup]") {
    std::vector<std::string> values{"a"};
    CHECK(push_unique(values, std::string("b")));
    CHECK_FALSE(push_unique(values, std::string("a")));
    const std::string again = "b";
    CHECK_FALSE(push_unique(values, again));
    CHECK(values == std::vector<std::string>{"a", "b"});
}

TEST_CASE("find_ptr points into the range, or is null", "[core][lookup]") {
    std::vector<int> numbers{1, 2, 3};
    REQUIRE(find_ptr(numbers, 2) == &numbers[1]);
    CHECK(find_ptr(numbers, 9) == nullptr);
    *find_ptr(numbers, 3) = 30;
    CHECK(numbers[2] == 30);

    const std::vector<std::pair<int, std::string>> pairs{{1, "one"}, {2, "two"}};
    const auto* const two = find_ptr(pairs, 2, &std::pair<int, std::string>::first);
    REQUIRE(two != nullptr);
    CHECK(two->second == "two");
}

TEST_CASE("find_ptr_if takes a predicate", "[core][lookup]") {
    const std::vector<int> numbers{1, 2, 3, 4};
    const int* const even = find_ptr_if(numbers, [](int n) { return n % 2 == 0; });
    REQUIRE(even != nullptr);
    CHECK(*even == 2);
    CHECK(find_ptr_if(numbers, [](int n) { return n > 9; }) == nullptr);
}

TEST_CASE("find_mapped gives the value, mutable only for a mutable map", "[core][lookup]") {
    std::map<std::string, int> map{{"a", 1}};
    REQUIRE(find_mapped(map, "a") != nullptr);
    *find_mapped(map, "a") = 5;
    CHECK(map.at("a") == 5);
    CHECK(find_mapped(map, "b") == nullptr);

    const auto& view = map;
    static_assert(std::is_same_v<decltype(find_mapped(view, "a")), const int*>);
    CHECK(*find_mapped(view, "a") == 5);
}
