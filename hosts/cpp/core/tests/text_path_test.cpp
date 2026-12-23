#include "lunebar/core/path.hpp"
#include "lunebar/core/text.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar::core;

TEST_CASE("normalize_path drops dot segments and repeated slashes", "[path]") {
    REQUIRE(normalize_path("/home/u/./x/../init.js") == "/home/u/init.js");
    REQUIRE(normalize_path("//a///b/") == "/a/b");
    REQUIRE(normalize_path("a/b/../../..").empty());
    REQUIRE(normalize_path("/../a") == "/a");
    REQUIRE(normalize_path("/") == "/");
    REQUIRE(normalize_path("").empty());
}

TEST_CASE("ASCII case folding leaves every other byte alone", "[text]") {
    CHECK(ascii_lower("Content-TYPE: 7") == "content-type: 7");
    CHECK(ascii_lower("\xC3\x89t\xC3\xA9") == "\xC3\x89t\xC3\xA9"); // not locale-dependent
    CHECK(ascii_lower(std::string_view("A\0B", 3)) == std::string("a\0b", 3));
    CHECK(equals_ignore_ascii_case("Org.Gnome.Files", "org.gnome.files"));
    CHECK_FALSE(equals_ignore_ascii_case("abc", "abx"));
    CHECK_FALSE(equals_ignore_ascii_case("abc", "ab"));
    CHECK(equals_ignore_ascii_case("", ""));
}

TEST_CASE("percent_decode rejects malformed escapes", "[text]") {
    REQUIRE(percent_decode("/my%20cfg/a%2Fb").value() == "/my cfg/a/b");
    REQUIRE_FALSE(percent_decode("100%"));
    REQUIRE_FALSE(percent_decode("%4"));
    REQUIRE_FALSE(percent_decode("%zz"));
    REQUIRE(percent_decode("").value().empty());
}

TEST_CASE("is_valid_utf8 checks every sequence", "[text]") {
    REQUIRE(is_valid_utf8(""));
    REQUIRE(is_valid_utf8("plain"));
    REQUIRE(is_valid_utf8("calf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80"));
    REQUIRE_FALSE(is_valid_utf8("\xFF"));
    REQUIRE_FALSE(is_valid_utf8("\xC3"));             // truncated
    REQUIRE_FALSE(is_valid_utf8("\xC0\x80"));         // overlong
    REQUIRE_FALSE(is_valid_utf8("\xED\xA0\x80"));     // surrogate
    REQUIRE_FALSE(is_valid_utf8("\xF4\x90\x80\x80")); // past U+10FFFF
    REQUIRE_FALSE(is_valid_utf8("\x80"));             // stray continuation
}
