#include "lunebar/core/async_op.hpp"
#include "lunebar/services/compositor/refetch.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

#include <deque>

using namespace lunebar;
using namespace lunebar::services::compositor;

namespace {

// Each fetch waits for the test to answer it.
struct Backend {
    testing::FakeScheduler scheduler;
    std::deque<core::Completion<int>> waiting;
    std::size_t fetches = 0;
    std::vector<int> set;
    std::size_t published = 0;
    Refetcher<int> refetcher{
        scheduler,
        {.backend = "fake",
         .fetch = [this](std::stop_token stop) { return fetch(std::move(stop)); },
         .set = [this](int snapshot) { set.push_back(snapshot); },
         .publish = [this] { ++published; }}};

    core::Task<int> fetch(std::stop_token stop) {
        ++fetches;
        co_return co_await core::await_callback<int>(
            scheduler, std::move(stop),
            [this](const core::Completion<int>& done) -> std::move_only_function<void()> {
                waiting.push_back(done);
                return [] {};
            });
    }

    void answer(int snapshot) {
        waiting.front().set_value(snapshot);
        waiting.pop_front();
        scheduler.run_until_idle();
    }
    void fail(const std::string& reason) {
        waiting.front().set_error(core::Error::failed(reason));
        waiting.pop_front();
        scheduler.run_until_idle();
    }
    void start_first(core::TaskScope& scope, bool& done) {
        scope.spawn(
            [](std::stop_token stop, Backend* self, bool* finished) -> core::Task<void> {
                co_await self->refetcher.first_snapshot(std::move(stop));
                *finished = true;
            },
            this, &done);
        scheduler.run_until_idle();
    }
};

} // namespace

TEST_CASE("the first snapshot is set and published", "[refetch]") {
    Backend backend;
    core::TaskScope scope;
    bool done = false;
    backend.start_first(scope, done);
    CHECK_FALSE(done);
    backend.answer(7);
    CHECK(done);
    CHECK(backend.set == std::vector{7});
    CHECK(backend.published == 1);
}

TEST_CASE("an event before the first snapshot only makes it stale", "[refetch]") {
    Backend backend;
    core::TaskScope scope;
    bool done = false;
    backend.start_first(scope, done);
    backend.refetcher.events_applied(false, true);
    backend.refetcher.events_applied(true, false);
    CHECK(backend.fetches == 1);
    backend.answer(1);
    // The snapshot began before the events, so another follows it.
    backend.scheduler.run_until_idle();
    CHECK(backend.fetches == 2);
    backend.answer(2);
    CHECK(backend.set == std::vector{1, 2});
    CHECK(backend.fetches == 2);
}

TEST_CASE("an in-place event publishes, and a fetch under way is repeated", "[refetch]") {
    Backend backend;
    core::TaskScope scope;
    bool done = false;
    backend.start_first(scope, done);
    backend.answer(1);
    REQUIRE(backend.published == 1);
    backend.refetcher.events_applied(true, false);
    CHECK(backend.published == 2);
    CHECK(backend.fetches == 1);

    backend.refetcher.refresh();
    backend.scheduler.run_until_idle();
    REQUIRE(backend.fetches == 2);
    // The fetch under way began before this event, so its snapshot may not show it.
    backend.refetcher.events_applied(true, false);
    backend.answer(2);
    CHECK(backend.fetches == 3);
    backend.answer(3);
    CHECK(backend.set == std::vector{1, 2, 3});
    CHECK(backend.fetches == 3);
}

TEST_CASE("an event during a failed fetch fetches again, and a failure alone does not",
          "[refetch]") {
    Backend backend;
    core::TaskScope scope;
    bool done = false;
    backend.start_first(scope, done);
    backend.answer(1);

    backend.refetcher.refresh();
    backend.scheduler.run_until_idle();
    backend.fail("down");
    // No event since: it waits for the next one, not asking in a loop.
    CHECK(backend.fetches == 2);
    CHECK(backend.set == std::vector{1});

    backend.refetcher.refresh();
    backend.scheduler.run_until_idle();
    backend.refetcher.refresh();
    backend.fail("down");
    CHECK(backend.fetches == 4);
    backend.answer(2);
    CHECK(backend.set == std::vector{1, 2});
}

TEST_CASE("a failed first snapshot ends the start, and a later event fetches", "[refetch]") {
    Backend backend;
    core::TaskScope scope;
    bool done = false;
    backend.start_first(scope, done);
    backend.fail("no socket");
    CHECK_FALSE(done);
    backend.refetcher.refresh();
    backend.scheduler.run_until_idle();
    CHECK(backend.fetches == 2);
}
