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

TEST_CASE("a broken sequence is replaced as String::from_utf8_lossy does", "[core][lines]") {
    using lunebar::core::to_valid_utf8;
    const std::string bad = "\xEF\xBF\xBD";
    const auto bads = [&bad](int count) {
        std::string out;
        for (int i = 0; i < count; ++i) {
            out += bad;
        }
        return out;
    };
    CHECK(to_valid_utf8("\xED\xA0\x80") == bads(3));     // a surrogate
    CHECK(to_valid_utf8("\xE0\x80\x80") == bads(3));     // overlong
    CHECK(to_valid_utf8("\xF4\x90\x80\x80") == bads(4)); // past U+10FFFF
    CHECK(to_valid_utf8("\xE2\x82x") == bad + "x");      // one truncated sequence
    CHECK(to_valid_utf8("\xF0\x9F\x98\x80") == "\xF0\x9F\x98\x80");
}

TEST_CASE("a line that never ends is passed on at the cap", "[core][lines]") {
    LineSplitter splitter;
    CHECK_FALSE(splitter.push(std::string(LineSplitter::kMaxLine, 'x')));
    const auto batch = splitter.push("y");
    REQUIRE(batch);
    CHECK(batch->size() == LineSplitter::kMaxLine + 1);
    CHECK_FALSE(splitter.finish());
}
