#include "lunebar/core/lines.hpp"
#include "lunebar/core/text.hpp"

#include <catch2/catch_test_macros.hpp>

using lunebar::core::LineSplitter;

TEST_CASE("lines complete across chunks", "[core][lines]") {
    LineSplitter splitter;
    CHECK(splitter.push("a\nb") == "a");
    CHECK(splitter.push("c\r\nd\n\n") == "bc\nd\n");
    CHECK_FALSE(splitter.push("tail"));
    CHECK(splitter.finish() == "tail");
    CHECK_FALSE(splitter.finish());
}

TEST_CASE("broken UTF-8 in a line is replaced", "[core][lines]") {
    CHECK(LineSplitter().push("\xff\n") == "\xEF\xBF\xBD");
    CHECK(lunebar::core::to_valid_utf8("ok \xE2\x82") == "ok \xEF\xBF\xBD");
    CHECK(lunebar::core::to_valid_utf8("\xE2\x82\xAC") == "\xE2\x82\xAC");
}

TEST_CASE("a line that never ends is passed on at the cap", "[core][lines]") {
    LineSplitter splitter;
    CHECK_FALSE(splitter.push(std::string(LineSplitter::kMaxLine, 'x')));
    const auto batch = splitter.push("y");
    REQUIRE(batch);
    CHECK(batch->size() == LineSplitter::kMaxLine + 1);
    CHECK_FALSE(splitter.finish());
}
