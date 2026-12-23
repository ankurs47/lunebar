#include "lunebar/core/error.hpp"
#include "lunebar/services/compositor/sway/sway.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "sway_fixture.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace lunebar;
using namespace lunebar::services;
using namespace lunebar::services::compositor;
using namespace lunebar::services::compositor::sway;
using Catch::Matchers::ContainsSubstring;

namespace {

struct Started {
    testing::FakeScheduler scheduler;
    testing::FakeSway sockets{scheduler};
    Items items;
    Sway sway{scheduler, sockets, std::string(testing::FakeSway::kSocket)};
    core::TaskScope scope;
    std::optional<Caps> caps;
    std::string failure;
    bool done = false;

    void start() {
        scope.spawn(
            [](std::stop_token stop, Started* self) -> core::Task<void> {
                try {
                    self->caps = co_await self->sway.start(Wayland{nullptr}, self->items, stop);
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

TEST_CASE("connecting fills the lists", "[sway]") {
    Started started;
    started.start();
    REQUIRE(started.done);
    CHECK(started.failure.empty());
    const auto& lists = started.items.lists();
    CHECK(lists.workspaces.size() == 3);
    CHECK(lists.windows.size() == 3);
    CHECK(lists.keyboard_layouts.current_name() == "German");
    CHECK_FALSE(lists.mode);
}

// Sway's socket has a small listen backlog: concurrent connections were refused while it was busy.
TEST_CASE("a snapshot comes over one connection", "[sway]") {
    Started started;
    started.start();
    // The subscription and the snapshot.
    CHECK(started.sockets.connections() == 2);
}

TEST_CASE("a mode event applies in place and others fetch a snapshot", "[sway]") {
    Started started;
    started.start();
    started.sockets.event(kModeEvent, R"({"change":"resize","pango_markup":true})");
    CHECK(started.items.lists().mode == "resize");
    CHECK(started.sockets.connections() == 2);
    started.sockets.set_reply(kGetWorkspaces, "[]");
    started.sockets.event(kEvent | 0U, R"({"change":"focus"})");
    started.scheduler.run_until_idle();
    CHECK(started.items.lists().workspaces.empty());
    CHECK(started.sockets.connections() == 3);
}

TEST_CASE("events in one burst fetch once, and a split message is applied whole", "[sway]") {
    Started started;
    started.start();
    started.sockets.event_bytes(frame(kEvent | 0U, "{}") + frame(kEvent | 1U, "{}"));
    started.scheduler.run_until_idle();
    CHECK(started.sockets.connections() == 3);
    const auto bytes = frame(kModeEvent, R"({"change":"resize"})");
    started.sockets.event_bytes(std::string_view(bytes).substr(0, 9));
    CHECK_FALSE(started.items.lists().mode);
    started.sockets.event_bytes(std::string_view(bytes).substr(9));
    CHECK(started.items.lists().mode == "resize");
}

TEST_CASE("commands name workspaces", "[sway]") {
    Started started;
    started.start();
    CHECK(started.sway.run(Command::focus_workspace("9")));
    started.scheduler.run_until_idle();
    const auto commands = started.sockets.take_commands();
    REQUIRE(commands.size() == 1);
    CHECK(commands[0] == R"(workspace --no-auto-back-and-forth "web")");
    CHECK(started.sockets.connections() == 3);
}

TEST_CASE("a command for a workspace that isn't there is an error at once", "[sway]") {
    Started started;
    started.start();
    CHECK(started.sway.run(Command::focus_workspace("77")).error() == R"(no such workspace: "77")");
    CHECK(started.sockets.take_commands().empty());
}

TEST_CASE("a refused command is an error", "[sway]") {
    testing::FakeScheduler scheduler;
    testing::FakeSway sockets(
        scheduler, R"([{"success":false,"parse_error":false,"error":"No matching node."}])");
    core::TaskScope scope;
    std::string failure;
    scope.spawn(
        [](std::stop_token stop, testing::FakeSway* fake, core::Scheduler* timers,
           std::string* reason) -> core::Task<void> {
            try {
                const auto replies =
                    co_await ask(*timers, *fake, testing::FakeSway::kSocket,
                                 {{.kind = kRunCommand, .payload = "[con_id=1] kill"}}, stop);
                if (const auto result = outcome(replies.front()); !result) {
                    *reason = result.error();
                }
            } catch (const core::Error& error) {
                *reason = error.what();
            }
        },
        &sockets, &scheduler, &failure);
    scheduler.run_until_idle();
    CHECK(failure == "No matching node.");
}

TEST_CASE("a request nobody answers times out", "[sway]") {
    testing::FakeScheduler scheduler;
    testing::FakeSway sockets(scheduler);
    sockets.go_quiet();
    core::TaskScope scope;
    std::string failure;
    scope.spawn(
        [](std::stop_token stop, testing::FakeSway* fake, core::Scheduler* timers,
           std::string* reason) -> core::Task<void> {
            try {
                static_cast<void>(co_await ask(*timers, *fake, testing::FakeSway::kSocket,
                                               {{.kind = kGetTree, .payload = ""}}, stop));
            } catch (const core::Error& error) {
                *reason = error.what();
            }
        },
        &sockets, &scheduler, &failure);
    scheduler.run_until_idle();
    CHECK(failure.empty());
    scheduler.advance(kAnswerTimeout);
    CHECK_THAT(failure, ContainsSubstring("no answer within 2 s"));
}

TEST_CASE("without a socket it fails", "[sway]") {
    testing::FakeScheduler scheduler;
    testing::FakeSway sockets(scheduler);
    Items items;
    Sway sway(scheduler, sockets, std::nullopt);
    core::TaskScope scope;
    std::string failure;
    scope.spawn(
        [](std::stop_token stop, Sway* backend, Items* lists,
           std::string* reason) -> core::Task<void> {
            try {
                static_cast<void>(co_await backend->start(Wayland{nullptr}, *lists, stop));
            } catch (const core::Error& error) {
                *reason = error.what();
            }
        },
        &sway, &items, &failure);
    scheduler.run_until_idle();
    CHECK(failure == "SWAYSOCK isn't set");
    CHECK_FALSE(sway.run(Command::of(Command::Kind::Quit)));
}

TEST_CASE("a refused connection fails to start, naming the socket", "[sway]") {
    Started started;
    started.sockets.refuse();
    started.start();
    CHECK(started.done);
    CHECK_FALSE(started.caps);
    CHECK_THAT(started.failure, ContainsSubstring(testing::FakeSway::kSocket));
}

TEST_CASE("a subscription Sway refuses fails to start", "[sway]") {
    Started started;
    started.sockets.refuse_subscription();
    started.start();
    CHECK(started.done);
    CHECK_THAT(started.failure, ContainsSubstring("refused the subscription"));
}

TEST_CASE("stopping drops the event stream", "[sway]") {
    Started started;
    started.start();
    REQUIRE(started.sockets.events_open());
    started.sway.stop();
    CHECK_FALSE(started.sockets.events_open());
}

TEST_CASE("caps are sways", "[sway]") {
    const auto caps = ipc_caps();
    CHECK(caps.has(Cap::Modes));
    CHECK(caps.has(Cap::Fullscreen));
    CHECK(caps.has(Cap::MoveWindows));
    CHECK_FALSE(caps.has(Cap::Columns));
    CHECK_FALSE(caps.has(Cap::Overview));
    CHECK_FALSE(caps.has(Cap::PopupKeys));
    CHECK_FALSE(caps.has(Cap::EntryKeys));
}

TEST_CASE("bytes that aren't Sway's end the stream, once", "[sway]") {
    Started started;
    started.start();
    started.sockets.event_bytes("not an i3 message at all");
    // What came after the bad bytes isn't read as messages either.
    started.sockets.event(kModeEvent, R"({"change":"resize"})");
    CHECK_FALSE(started.items.lists().mode);
}
