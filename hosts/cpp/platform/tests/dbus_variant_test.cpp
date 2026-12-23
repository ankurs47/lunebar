#include "lunebar/platform/dbus/variant.hpp"

#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace lunebar::platform::dbus;

namespace {

OwnedVariant parse(const char* type, const char* text) {
    GError* error = nullptr;
    OwnedVariant variant(g_variant_parse(G_VARIANT_TYPE(type), text, nullptr, nullptr, &error));
    if (error != nullptr) {
        g_error_free(error);
    }
    REQUIRE(variant);
    return variant;
}

Json json_of(const char* type, const char* text) {
    return to_json(parse(type, text).get());
}

std::string printed(const OwnedVariant& variant) {
    const std::unique_ptr<char, decltype(&g_free)> text(g_variant_print(variant.get(), TRUE),
                                                        g_free);
    return text.get();
}

std::string sent(const Json& value, const char* type) {
    const auto made = from_json(value, G_VARIANT_TYPE(type));
    REQUIRE(made);
    return printed(*made);
}

std::string refused(const Json& value, const char* type) {
    const auto made = from_json(value, G_VARIANT_TYPE(type));
    REQUIRE_FALSE(made);
    return made.error();
}

} // namespace

TEST_CASE("basic types become JSON values", "[platform][dbus]") {
    CHECK(json_of("b", "true") == Json(true));
    CHECK(json_of("y", "7") == Json(7));
    CHECK(json_of("n", "-3") == Json(-3));
    CHECK(json_of("t", "18446744073709551615") == Json(std::numeric_limits<std::uint64_t>::max()));
    CHECK(json_of("d", "1.5") == Json(1.5));
    CHECK(json_of("s", "'hi'") == Json("hi"));
    CHECK(json_of("o", "objectpath '/a/b'") == Json("/a/b"));
    CHECK(json_of("g", "signature 'a{sv}'") == Json("a{sv}"));
}

TEST_CASE("a double that is not finite is null", "[platform][dbus]") {
    CHECK(json_of("d", "inf").is_null());
    CHECK(json_of("d", "nan").is_null());
}

TEST_CASE("containers become arrays and objects", "[platform][dbus]") {
    CHECK(json_of("(si)", "('a', 2)") == Json::parse(R"(["a",2])"));
    CHECK(json_of("ai", "[1, 2, 3]") == Json::parse("[1,2,3]"));
    CHECK(json_of("a{sv}", "{'a': <1>, 'b': <'x'>}") == Json::parse(R"({"a":1,"b":"x"})"));
    CHECK(json_of("a{ib}", "{1: true}") == Json::parse(R"({"1":true})")); // the key's JSON text
    CHECK(json_of("v", "<<'inner'>>") == Json("inner"));
    CHECK(json_of("ms", "just 'x'") == Json("x"));
    CHECK(json_of("ms", "nothing").is_null());
}

TEST_CASE("a reply's values are listed", "[platform][dbus]") {
    const auto reply = parse("(is)", "(5, 'five')");
    CHECK(results(reply.get()) == std::vector<Json>{5, "five"});
}

TEST_CASE("JSON is sent as the type the method declares", "[platform][dbus]") {
    CHECK(sent(true, "b") == "true");
    CHECK(sent(200, "y") == "byte 0xc8");
    CHECK(sent(-5, "i") == "-5");
    CHECK(sent(5, "u") == "uint32 5");
    CHECK(sent(1.5, "d") == "1.5");
    CHECK(sent("hi", "s") == "'hi'");
    CHECK(sent("/a", "o") == "objectpath '/a'");
    CHECK(sent(Json::parse("[1,2]"), "ai") == "[1, 2]");
    CHECK(sent(Json::parse(R"(["a",2])"), "(si)") == "('a', 2)");
    CHECK(sent(Json::parse(R"({"a":1})"), "a{si}") == "{'a': 1}");
    CHECK(sent(Json::parse(R"({"3":"x"})"), "a{us}") == "{uint32 3: 'x'}");
    CHECK(sent(nullptr, "ms") == "@ms nothing");
    CHECK(sent("x", "ms") == "@ms 'x'");
}

TEST_CASE("a v guesses its type from the JSON", "[platform][dbus]") {
    CHECK(sent(true, "v") == "<true>");
    CHECK(sent(5, "v") == "<5>");
    CHECK(sent(5'000'000'000LL, "v") == "<int64 5000000000>");
    CHECK(sent(1.5, "v") == "<1.5>");
    CHECK(sent("x", "v") == "<'x'>");
    CHECK(sent(Json::parse(R"({"a":[1,"b"]})"), "v") == "<{'a': <[<1>, <'b'>]>}>");
    CHECK(refused(nullptr, "v") == "null can't be sent as a variant");
}

TEST_CASE("a value that does not fit says so", "[platform][dbus]") {
    CHECK(refused(300, "y") == "300 doesn't fit D-Bus type y");
    CHECK(refused(-1, "u") == "-1 doesn't fit D-Bus type u");
    CHECK(refused(1.5, "i") == "1.5 doesn't fit D-Bus type i");
    CHECK(refused("x", "b") == "\"x\" doesn't fit D-Bus type b");
    CHECK(refused("no path", "o") == "\"no path\" doesn't fit D-Bus type o");
    CHECK(refused(Json::parse(R"({"a":1})"), "ai") == "{\"a\":1} is not an array");
    CHECK(refused(Json::parse("[1]"), "a{si}") == "[1] is not an object");
    CHECK(refused(Json::parse("[1]"), "(si)") == "[1] doesn't have 2 items");
    CHECK(refused(1, "h") == "can't send a value of type h");
    CHECK(refused(1, "*") == "can't send a value of type *");
}

TEST_CASE("arguments are matched to the signatures", "[platform][dbus]") {
    const std::vector<Json> values{2, "x"};
    const std::vector<std::string> signatures{"i", "s"};
    const auto made = arguments(values, signatures);
    REQUIRE(made);
    CHECK(printed(*made) == "(2, 'x')");
    CHECK(arguments(std::vector<Json>{1}, signatures).error() == "takes 2 arguments, not 1");
    CHECK(arguments(std::vector<Json>{1, 2}, std::vector<std::string>{"i"}).error() ==
          "takes 1 argument, not 2");
    CHECK(arguments(values, std::vector<std::string>{"i", "(("}).error() == "a bad signature: ((");
    CHECK(arguments({}, {}).has_value());
}

TEST_CASE("a string GLib would refuse is refused first", "[platform][dbus]") {
    const Json surrogate = std::string("\xED\xA0\x80"); // what a lone `\uD800` encodes to
    const Json with_nul = std::string("a\0b", 3);
    for (const auto* type : {"s", "o", "g"}) {
        CAPTURE(type);
        CHECK(refused(surrogate, type).ends_with(std::string(" doesn't fit D-Bus type ") + type));
        CHECK(refused(with_nul, type).ends_with(std::string(" doesn't fit D-Bus type ") + type));
    }
    // Shown in a message that names the whole value, not thrown on.
    CHECK(refused(Json::array({surrogate}), "(ss)").ends_with(" doesn't have 2 items"));
}

TEST_CASE("a signature with a NUL in it is bad", "[platform][dbus]") {
    const std::vector<Json> values{1};
    const std::vector<std::string> signatures{std::string("i\0((", 4)};
    CHECK(arguments(values, signatures).error().starts_with("a bad signature"));
}
