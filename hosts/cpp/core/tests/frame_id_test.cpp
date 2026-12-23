#include "lunebar/core/frame_id.hpp"

#include <catch2/catch_test_macros.hpp>

using lunebar::core::find_frame_id;
using lunebar::core::FrameId;

TEST_CASE("a number or string id at the top is found", "[core][frame_id]") {
    CHECK(find_frame_id(R"({"id": 4, "type": "result"})", "id") == FrameId(4.0));
    CHECK(find_frame_id(R"({"type":"x","id":"abc"})", "id") == FrameId(std::string("abc")));
    CHECK(find_frame_id(R"({"seq": 7})", "seq") == FrameId(7.0));
    CHECK(find_frame_id(R"({"id": -2.5e1})", "id") == FrameId(-25.0));
    CHECK(find_frame_id(R"({"id":"a\"b\u00e9\ud83d\ude00"})", "id") ==
          FrameId(std::string("a\"b\xC3\xA9\xF0\x9F\x98\x80")));
}

TEST_CASE("nested values are skipped and their ids ignored", "[core][frame_id]") {
    const auto* const text =
        R"({"a": {"id": 1, "b": [1, {"id": 2}]}, "s": "}{\"id\": 3", "n": null, "id": 9})";
    CHECK(find_frame_id(text, "id") == FrameId(9.0));
    CHECK_FALSE(find_frame_id(R"({"event": {"id": 1}})", "id"));
}

TEST_CASE("what is not an object or has no usable id has none", "[core][frame_id]") {
    for (const char* text :
         {"", "[1]", "7", "nope", "{}", R"({"id": null})", R"({"id": true})", R"({"id": [1]})",
          R"({"id": {"x": 1}})", R"({"other": 1})", R"({"a": "unterminated)"}) {
        CHECK_FALSE(find_frame_id(text, "id"));
    }
}

TEST_CASE("a malformed number or an unpaired surrogate is not an id", "[core][frame_id]") {
    for (const char* text : {R"({"id": 01})", R"({"id": 1e+})", R"({"id": 1.})", R"({"id": -})",
                             R"({"id": 1x})", R"({"id": 1e})", R"({"id": "\ud800"})",
                             R"({"id": "\udc00"})", R"({"id": "\ud800\u0041"})"}) {
        CHECK_FALSE(find_frame_id(text, "id"));
    }
    CHECK(find_frame_id(R"({"id":0})", "id") == FrameId(0.0));
    CHECK(find_frame_id(R"({"id": 1.5E+2 })", "id") == FrameId(150.0));
    CHECK(find_frame_id(R"({"id":-0.25,"x":1})", "id") == FrameId(-0.25));
}

TEST_CASE("the scan stops at the id, so a broken rest still has one", "[core][frame_id]") {
    CHECK(find_frame_id(R"({"id": 1, broken)", "id") == FrameId(1.0));
}
