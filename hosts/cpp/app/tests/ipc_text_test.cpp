#include "lunebar/app/ipc/text.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar::app::ipc;

namespace {

std::string text_of(const std::string& command, const std::string& json,
                    const std::vector<std::string>& args = {}) {
    auto request = Request::of(command);
    for (const auto& arg : args) {
        request.args.push_back(arg);
    }
    return text(request, Json::parse(json));
}

} // namespace

TEST_CASE("a handler's strings print as is, null as nothing, the rest as JSON", "[app][ipc]") {
    CHECK(text_of("call", R"("on")", {"vpn"}) == "on");
    CHECK(text_of("call", "null", {"vpn"}).empty());
    CHECK(text_of("call", "[1,2]", {"vpn"}) == "[1,2]");
    CHECK(text_of("call", R"(["a","b"])", {"vpn"}) == R"(["a","b"])");
    CHECK(text_of("call", "[]", {"vpn"}) == "[]");
    CHECK(text_of("call", R"({"a":1})", {"vpn"}) == R"({"a":1})");
}

TEST_CASE("call with no name lists the handlers, one per line", "[app][ipc]") {
    CHECK(text_of("call", R"(["theme","vpn"])") == "theme\nvpn");
    CHECK(text_of("call", "[]").empty());
}

TEST_CASE("info prints as key and value lines", "[app][ipc]") {
    CHECK(text_of("info", R"({"version":"0.1.0","pid":7,"caps":["blur","workspaces"]})") ==
          "version: 0.1.0\npid: 7\ncaps: blur, workspaces");
}

TEST_CASE("outputs print as a table", "[app][ipc]") {
    const std::string outputs = R"([{
        "connector": "DP-1", "make": "Dell", "model": "U2720Q", "description": "Dell U2720Q",
        "bars": [{"name": "main", "visible": true}, {"name": "side", "visible": false}]}])";
    CHECK(text_of("outputs", outputs) ==
          "CONNECTOR  MAKE  MODEL   DESCRIPTION  BARS\n"
          "DP-1       Dell  U2720Q  Dell U2720Q  main, side (hidden)");
    CHECK(text_of("outputs", R"([{"connector": "A"}])") ==
          "CONNECTOR  MAKE  MODEL  DESCRIPTION  BARS\n"
          "A          -     -      -            -");
}

TEST_CASE("services print a row per feed", "[app][ipc]") {
    const std::string services = R"([{
        "name": "compositor", "subscribers": 2,
        "feeds": [{"name": "workspaces", "state": "running", "readers": 1}]}])";
    CHECK(text_of("services", services) ==
          "SERVICE     FEED        STATE    READERS  SUBSCRIBERS  LAST ERROR\n"
          "compositor  workspaces  running  1        2            -");
}

TEST_CASE("a service's last error is on its first row and cut to fit", "[app][ipc]") {
    const auto services = R"({"name": "station", "subscribers": null,
        "last_error": {"at": 1, "text": "init.js:3: Error: )" +
                          std::string(80, 'x') +
                          R"("},
        "feeds": [{"name": "a", "state": "running", "readers": 1},
                  {"name": "b", "state": "stopped", "readers": 0}]})";
    const auto table = text_of("services", "[" + services + "]");
    const auto first = table.find('\n');
    const auto second = table.find('\n', first + 1);
    const auto third = table.find('\n', second + 1);
    const auto row_a = table.substr(first + 1, second - first - 1);
    const auto row_b = table.substr(second + 1, third - second - 1);
    CHECK(row_a.contains("init.js:3: Error: xxx"));
    CHECK(row_a.ends_with("…"));
    CHECK(row_b.ends_with(" -"));
}

TEST_CASE("a service with no feeds is one row", "[app][ipc]") {
    CHECK(text_of("services", R"([{"name": "tray", "subscribers": 0}])") ==
          "SERVICE  FEED  STATE  READERS  SUBSCRIBERS  LAST ERROR\n"
          "tray     -     -      -        0            -");
}
