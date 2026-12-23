#include "lunebar/services/compositor/niri/niri.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "niri_fixture.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>

using namespace lunebar;
using namespace lunebar::services;
using namespace lunebar::services::compositor;
using namespace lunebar::services::compositor::niri;

namespace {

struct Started {
    testing::FakeScheduler scheduler;
    testing::FakeNiri sockets{scheduler};
    Items items;
    Niri niri{scheduler, sockets, testing::FakeNiri::kSocket};
    core::TaskScope scope;
    std::optional<Caps> caps;
    std::string failure;
    bool done = false;

    void start() {
        scope.spawn(
            [](std::stop_token stop, Started* self) -> core::Task<void> {
                try {
                    self->caps = co_await self->niri.start(Wayland{nullptr}, self->items, stop);
                } catch (const core::Error& error) {
                    self->failure = error.what();
                }
                self->done = true;
            },
            this);
        scheduler.run_until_idle();
    }
};

} // namespace

TEST_CASE("starting waits for the whole snapshot", "[niri]") {
    Started started;
    started.start();
    REQUIRE(started.done);
    CHECK(started.failure.empty());
    const auto& lists = started.items.lists();
    REQUIRE(lists.workspaces.size() == 1);
    CHECK(lists.workspaces[0].output == "DP-2");
    CHECK(lists.windows[0].column == 2);
    CHECK(lists.keyboard_layouts.current_name() == "English (US)");
    CHECK(lists.overview);
    CHECK(started.caps->has(Cap::Overview));
    CHECK(started.caps->has(Cap::Columns));
    CHECK(started.caps->has(Cap::EntryKeys));
    CHECK_FALSE(started.caps->has(Cap::Fullscreen));
    CHECK_FALSE(started.caps->has(Cap::Blur));
}

TEST_CASE("the lists alone aren't the snapshot", "[niri]") {
    testing::FakeScheduler scheduler;
    testing::FakeNiri sockets(scheduler);
    Items items;
    Niri niri(scheduler, sockets, testing::FakeNiri::kSocket);
    core::TaskScope scope;
    bool done = false;
    scope.spawn(
        [](std::stop_token stop, Niri* backend, Items* lists, bool* finished) -> core::Task<void> {
            static_cast<void>(co_await backend->start(Wayland{nullptr}, *lists, stop));
            *finished = true;
        },
        &niri, &items, &done);
    scheduler.run_until_idle();
    CHECK(done);
    CHECK(items.lists().overview);
}

TEST_CASE("an event after the snapshot is published", "[niri]") {
    Started started;
    started.start();
    started.sockets.event("{\"WindowFocusChanged\":{\"id\":null}}\n{\"OverviewOpenedOrClosed\":{"
                          "\"is_open\":false}}\n");
    CHECK_FALSE(started.items.lists().overview);
    CHECK_FALSE(started.items.lists().windows[0].focused);
    // A line split across reads is applied once whole.
    started.sockets.event(R"({"OverviewOpenedOrClosed":{"is_o)");
    CHECK_FALSE(started.items.lists().overview);
    started.sockets.event("pen\":true}}\n");
    CHECK(started.items.lists().overview);
}

TEST_CASE("each command goes on a connection of its own", "[niri]") {
    Started started;
    started.start();
    CHECK(started.niri.run(Command::of(Command::Kind::ToggleOverview)));
    CHECK(started.niri.run(Command::of(Command::Kind::NextKeyboardLayout)));
    started.scheduler.run_until_idle();
    auto lines = started.sockets.take_requests();
    std::ranges::sort(lines);
    REQUIRE(lines.size() == 2);
    CHECK(lines[0] == "{\"Action\":{\"SwitchLayout\":{\"layout\":\"Next\"}}}\n");
    CHECK(lines[1] == "{\"Action\":{\"ToggleOverview\":{}}}\n");
    // The event stream and the two commands.
    CHECK(started.sockets.connections() == 3);
    CHECK(started.sockets.events_open());
}

TEST_CASE("a refused command is an error", "[niri]") {
    Started started;
    started.sockets.answer("{\"Err\":\"no such window\"}\n");
    started.start();
    std::string failure;
    core::TaskScope scope;
    scope.spawn(
        [](std::stop_token stop, Started* self, std::string* reason) -> core::Task<void> {
            try {
                co_await send(self->scheduler, self->sockets, testing::FakeNiri::kSocket, "{}\n",
                              std::move(stop));
            } catch (const core::Error& error) {
                *reason = error.what();
            }
        },
        &started, &failure);
    started.scheduler.run_until_idle();
    CHECK(failure == "no such window");
}

TEST_CASE("a command nobody answers times out", "[niri]") {
    Started started;
    started.start();
    started.sockets.answer("");
    std::string failure;
    core::TaskScope scope;
    scope.spawn(
        [](std::stop_token stop, Started* self, std::string* reason) -> core::Task<void> {
            try {
                co_await send(self->scheduler, self->sockets, testing::FakeNiri::kSocket, "{}\n",
                              std::move(stop));
            } catch (const core::Error& error) {
                *reason = error.what();
            }
        },
        &started, &failure);
    started.scheduler.run_until_idle();
    CHECK(failure.empty());
    started.scheduler.advance(kAnswerTimeout);
    CHECK(failure == "no answer within 2 s");
}

TEST_CASE("without a socket it fails to start", "[niri]") {
    testing::FakeScheduler scheduler;
    testing::FakeNiri sockets(scheduler);
    Items items;
    Niri niri(scheduler, sockets, std::nullopt);
    core::TaskScope scope;
    std::string failure;
    scope.spawn(
        [](std::stop_token stop, Niri* backend, Items* lists,
           std::string* reason) -> core::Task<void> {
            try {
                static_cast<void>(
                    co_await backend->start(Wayland{nullptr}, *lists, std::move(stop)));
            } catch (const core::Error& error) {
                *reason = error.what();
            }
        },
        &niri, &items, &failure);
    scheduler.run_until_idle();
    CHECK(failure == "NIRI_SOCKET isn't set");
    CHECK_FALSE(niri.run(Command::of(Command::Kind::Quit)));
}

TEST_CASE("a refused connection fails to start, naming the socket", "[niri]") {
    Started started;
    started.sockets.refuse();
    started.start();
    CHECK(started.done);
    CHECK_FALSE(started.caps);
    CHECK_THAT(started.failure, Catch::Matchers::ContainsSubstring(testing::FakeNiri::kSocket));
    CHECK_THAT(started.failure, Catch::Matchers::ContainsSubstring("refused"));
}

TEST_CASE("an event stream that ends before the snapshot fails to start", "[niri]") {
    testing::FakeScheduler scheduler;
    testing::FakeNiri sockets(scheduler);
    sockets.withhold_snapshot();
    Items items;
    Niri niri(scheduler, sockets, testing::FakeNiri::kSocket);
    core::TaskScope scope;
    std::string failure;
    scope.spawn(
        [](std::stop_token stop, Niri* backend, Items* lists,
           std::string* reason) -> core::Task<void> {
            try {
                static_cast<void>(
                    co_await backend->start(Wayland{nullptr}, *lists, std::move(stop)));
            } catch (const core::Error& error) {
                *reason = error.what();
            }
        },
        &niri, &items, &failure);
    scheduler.run_until_idle();
    CHECK(failure.empty());
    sockets.end_events();
    scheduler.run_until_idle();
    CHECK(failure == "the event stream ended before its first snapshot");
}

TEST_CASE("stopping drops the event stream", "[niri]") {
    Started started;
    started.start();
    REQUIRE(started.sockets.events_open());
    started.niri.stop();
    CHECK_FALSE(started.sockets.events_open());
}
