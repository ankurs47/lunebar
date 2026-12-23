#include "lunebar/core/error.hpp"
#include "lunebar/core/http.hpp"
#include "lunebar/testing/fake_http_client.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <locale>
#include <optional>
#include <stdexcept>

using namespace std::chrono_literals;
using lunebar::core::http_hold_for;

TEST_CASE("a 429 or 503 holds a host back for what Retry-After says", "[core][http]") {
    const auto now = std::chrono::sys_days{std::chrono::year{2026} / 12 / 22} + 10h;
    CHECK(http_hold_for(200, "30", now) == 0s);
    CHECK(http_hold_for(503, "30", now) == 30s);
    CHECK(http_hold_for(429, " 7 ", now) == 7s);
    CHECK(http_hold_for(429, std::nullopt, now) == 60s);
    CHECK(http_hold_for(503, std::nullopt, now) == 0s);
    CHECK(http_hold_for(503, "soon", now) == 0s);
    CHECK(http_hold_for(429, "soon", now) == 60s);
    CHECK(http_hold_for(503, "99999", now) == 3600s);
    CHECK(http_hold_for(503, "Tue, 22 Dec 2026 10:02:00 GMT", now) == 120s);
    CHECK(http_hold_for(503, "Tue, 22 Dec 2026 09:00:00 GMT", now) == 0s);
}

TEST_CASE("url_host is the lower-case host", "[core][http]") {
    using lunebar::core::url_host;
    CHECK(url_host("https://Example.COM/a?b#c") == "example.com");
    CHECK(url_host("http://user:pw@host:8080/x") == "host");
    CHECK(url_host("http://[::1]:80/") == "[::1]");
    CHECK(url_host("nonsense") == "");
}

TEST_CASE("headers are found by any case", "[core][http]") {
    const std::vector<std::pair<std::string, std::string>> headers{{"content-type", "a"},
                                                                   {"x", "b"}};
    CHECK(lunebar::core::find_header(headers, "Content-Type") == "a");
    CHECK_FALSE(lunebar::core::find_header(headers, "y"));
}

TEST_CASE("a hold counts from the answer, and a huge or non-English Retry-After still holds",
          "[core][http]") {
    const auto now = std::chrono::sys_days{std::chrono::year{2026} / 12 / 22} + 10h;
    // More digits than any integer holds: the longest hold, not none.
    CHECK(http_hold_for(503, "18446744073709551615", now) == 3600s);
    CHECK(http_hold_for(429, "99999999999999999999999", now) == 3600s);
    // An HTTP date is English whatever the process locale is.
    std::optional<std::locale> german;
    try {
        german = std::locale("de_DE.UTF-8");
    } catch (const std::runtime_error& missing) {
        INFO("no German locale installed here: " << missing.what());
    }
    if (german) {
        const auto previous = std::locale::global(*german);
        CHECK(http_hold_for(503, "Tue, 22 Dec 2026 10:02:00 GMT", now) == 120s);
        std::locale::global(previous);
    }

    lunebar::testing::FakeScheduler scheduler;
    lunebar::testing::FakeHttpClient inner;
    lunebar::core::HoldingHttpClient client(inner, scheduler);
    inner.answer({.status = 503, .reason = "Busy", .headers = {{"retry-after", "20"}}, .body = ""});
    // The request takes 15 s: the host is held 20 s from the answer, not from the send.
    inner.while_in_flight([&scheduler] { scheduler.advance(15s); });
    std::string error;
    lunebar::core::TaskScope scope;
    const auto send = [&] {
        scope.spawn(
            [](lunebar::core::HttpClient& http) -> lunebar::core::Task<void> {
                static_cast<void>(co_await http.send({.method = "GET",
                                                      .url = "http://a.test/",
                                                      .headers = {},
                                                      .body = {},
                                                      .timeout = 1s},
                                                     {}));
            }(client),
            [&error](const lunebar::core::Error& failure) { error = failure.what(); });
    };
    send();
    inner.while_in_flight({});
    send();
    CHECK(error == "a.test asked to wait: 21 s more");
}

TEST_CASE("a held host fails at once until the hold passes", "[core][http]") {
    lunebar::testing::FakeScheduler scheduler;
    lunebar::testing::FakeHttpClient inner;
    lunebar::core::HoldingHttpClient client(inner, scheduler);
    inner.answer(
        {.status = 429, .reason = "Too Many", .headers = {{"retry-after", "5"}}, .body = ""});

    struct Outcome {
        std::optional<lunebar::core::HttpResponse> response;
        std::string error;
    };
    // The fake answers without suspending, so a send is over when `spawn` returns.
    const auto send = [&](const std::string& url) {
        Outcome out;
        lunebar::core::TaskScope scope;
        scope.spawn(
            [](lunebar::core::HttpClient& http, lunebar::core::HttpRequest request,
               Outcome& result) -> lunebar::core::Task<void> {
                result.response = co_await http.send(std::move(request), {});
            }(client, {.method = "GET", .url = url, .headers = {}, .body = {}, .timeout = 1s}, out),
            [&out](const lunebar::core::Error& error) { out.error = error.what(); });
        return out;
    };
    CHECK(send("http://a.test/x").response->status == 429);
    REQUIRE(inner.sent().size() == 1);
    CHECK(send("http://A.test/y").error ==
          "a.test asked to wait: 6 s more");               // the part second counts
    CHECK(inner.sent().size() == 1);                       // never sent
    CHECK(send("http://b.test/").response->status == 429); // another host is free
    scheduler.advance(5s);
    inner.answer({.status = 200, .reason = "OK", .headers = {}, .body = "fine"});
    CHECK(send("http://a.test/y").response->body == "fine");
}
