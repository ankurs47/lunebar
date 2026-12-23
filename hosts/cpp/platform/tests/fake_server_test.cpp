#include "lunebar/fakes/fake_server.hpp"
#include "lunebar/platform/soup_http_client.hpp"

#include "dbus_world.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace std::chrono_literals;
using lunebar::testing::World;

namespace {

struct Client {
    World w;
    platform::SoupHttpClient http{w.scheduler, "lunebar-test", std::nullopt};

    testing::Outcome<core::HttpResponse> get(const std::string& url,
                                             core::StringPairs headers = {}) {
        return w.wait(http.send(
            {.method = "GET", .url = url, .headers = std::move(headers), .body = {}, .timeout = 2s},
            w.scope.stop_token()));
    }
};

} // namespace

TEST_CASE("the fake server answers its routes and records the requests", "[platform][fakes]") {
    Client c;
    fakes::FakeServer server;
    server.route("/data", {.status = 201,
                           .headers = {{"Content-Type", "application/json"}, {"X-Extra", "1"}},
                           .body = R"({"a":1})"});
    const auto found = c.get(server.url() + "/data?x=1&y=2", {{"X-Seen", "yes"}});
    REQUIRE(found.value);
    CHECK(found.value->status == 201);
    CHECK(found.value->body == R"({"a":1})");
    CHECK(core::find_header(found.value->headers, "x-extra") == "1");
    const auto missing = c.get(server.url() + "/nope");
    REQUIRE(missing.value);
    CHECK(missing.value->status == 404);

    const auto hits = server.hits();
    REQUIRE(hits.size() == 2);
    CHECK(hits[0].method == "GET");
    CHECK(hits[0].path == "/data");
    CHECK(hits[0].query == "x=1&y=2");
    CHECK(core::find_header(hits[0].headers, "x-seen") == "yes");
    CHECK(hits[1].path == "/nope");
}

TEST_CASE("a route with an ETag answers 304 to its own tag", "[platform][fakes]") {
    Client c;
    fakes::FakeServer server;
    server.route("/tagged", {.status = 200, .headers = {{"ETag", "\"v1\""}}, .body = "body"});
    const auto fresh = c.get(server.url() + "/tagged", {{"If-None-Match", "\"v0\""}});
    REQUIRE(fresh.value);
    CHECK(fresh.value->status == 200);
    const auto same = c.get(server.url() + "/tagged", {{"If-None-Match", "\"v1\""}});
    REQUIRE(same.value);
    CHECK(same.value->status == 304);
}
