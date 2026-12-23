#include "lunebar/services/compositor/hyprland/hyprland.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "hyprland_fixture.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>

using namespace lunebar;
using namespace lunebar::services;
using namespace lunebar::services::compositor;
using namespace lunebar::services::compositor::hyprland;

namespace {

struct Started {
    testing::FakeScheduler scheduler;
    testing::FakeHyprland sockets;
    Items items;
    Hyprland hyprland;
    core::TaskScope scope;
    std::optional<Caps> caps;
    std::string failure;
    bool done = false;

    explicit Started(std::string status = "{}")
        : sockets(scheduler, std::move(status)), hyprland(scheduler, sockets, "/run", "test") {}

    void start() {
        scope.spawn(
            [](std::stop_token stop, Started* self) -> core::Task<void> {
                try {
                    self->caps = co_await self->hyprland.start(Wayland{nullptr}, self->items, stop);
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

TEST_CASE("starting publishes the first snapshot and picks the syntax", "[hyprland]") {
    Started started(R"({"configProvider": "lua"})");
    started.start();
    REQUIRE(started.done);
    CHECK(started.failure.empty());
    CHECK(started.hyprland.syntax() == Syntax::Lua);
    const auto& lists = started.items.lists();
    CHECK(lists.workspaces.size() == 3);
    CHECK(lists.windows[1].app_id == "firefox");
    CHECK(lists.keyboard_layouts.current_name() == "de");
    CHECK_FALSE(lists.mode);
    CHECK(started.caps->has(Cap::Modes));
    CHECK(started.caps->has(Cap::EntryKeys));
    CHECK_FALSE(started.caps->has(Cap::Overview));
    CHECK_FALSE(started.caps->has(Cap::Columns));
    CHECK_FALSE(started.caps->has(Cap::Blur));
}

TEST_CASE("events apply in place or fetch a new snapshot", "[hyprland]") {
    Started started("unknown request");
    started.start();
    REQUIRE(started.done);
    CHECK(started.hyprland.syntax() == Syntax::Hyprlang);
    static_cast<void>(started.sockets.take_requests());
    started.sockets.event("submap>>resize\nwindowtitlev2>>5653edaa7970,vim\n");
    started.scheduler.run_until_idle();
    CHECK(started.items.lists().mode == "resize");
    CHECK(started.items.lists().windows[0].title == "vim");
    CHECK(started.sockets.take_requests().empty());

    started.sockets.reply("j/submap", "\"resize\"");
    started.sockets.reply("j/activewindow", "{}");
    started.sockets.event("workspacev2>>3,3\n");
    started.scheduler.run_until_idle();
    CHECK(std::ranges::none_of(started.items.lists().windows,
                               [](const Window& window) { return window.focused; }));
    CHECK(started.items.lists().mode == "resize");
}

TEST_CASE("an event split across reads is applied once whole", "[hyprland]") {
    Started started;
    started.start();
    started.sockets.event("submap>>res");
    started.scheduler.run_until_idle();
    CHECK_FALSE(started.items.lists().mode);
    started.sockets.event("ize\n");
    started.scheduler.run_until_idle();
    CHECK(started.items.lists().mode == "resize");
}

TEST_CASE("commands use the config's syntax and a connection each", "[hyprland]") {
    Started started(R"({"configProvider": "hyprlang"})");
    started.start();
    static_cast<void>(started.sockets.take_requests());
    CHECK(started.hyprland.run(Command::focus_workspace("3")));
    CHECK(started.hyprland.run(Command::of(Command::Kind::NextKeyboardLayout)));
    started.scheduler.run_until_idle();
    auto commands = started.sockets.take_commands();
    std::ranges::sort(commands);
    CHECK(commands ==
          std::vector<std::string>{"dispatch workspace 3", "switchxkblayout current next"});
}

TEST_CASE("a command Hyprland has no request for is an error", "[hyprland]") {
    Started started;
    started.start();
    const auto result = started.hyprland.run(Command::of(Command::Kind::ToggleOverview));
    REQUIRE_FALSE(result);
    CHECK(result.error() == "Hyprland has no overview");
    CHECK(started.sockets.take_commands().empty());
    CHECK_FALSE(started.hyprland.run(Command::close_window("not-an-address")));
}

TEST_CASE("a refused command is dispatched and its answer read", "[hyprland]") {
    Started started;
    started.start();
    started.sockets.reply("dispatch exit", "error: no");
    bool failed = false;
    core::TaskScope scope;
    scope.spawn(
        [](std::stop_token stop, Started* self, bool* refused) -> core::Task<void> {
            try {
                co_await dispatch(self->scheduler, self->sockets, testing::FakeHyprland::kRequests,
                                  "dispatch exit", std::move(stop));
            } catch (const core::Error& error) {
                *refused = std::string(error.what()) == "error: no";
            }
        },
        &started, &failed);
    started.scheduler.run_until_idle();
    CHECK(failed);
}

TEST_CASE("without an instance it fails to start", "[hyprland]") {
    testing::FakeScheduler scheduler;
    testing::FakeHyprland sockets(scheduler, "{}");
    Items items;
    Hyprland hyprland(scheduler, sockets, "/run", std::nullopt);
    core::TaskScope scope;
    std::string failure;
    scope.spawn(
        [](std::stop_token stop, Hyprland* backend, Items* lists,
           std::string* reason) -> core::Task<void> {
            try {
                static_cast<void>(
                    co_await backend->start(Wayland{nullptr}, *lists, std::move(stop)));
            } catch (const core::Error& error) {
                *reason = error.what();
            }
        },
        &hyprland, &items, &failure);
    scheduler.run_until_idle();
    CHECK(failure == "HYPRLAND_INSTANCE_SIGNATURE isn't set");
    CHECK_FALSE(hyprland.run(Command::of(Command::Kind::Quit)));
}

TEST_CASE("a refused connection fails to start, naming the socket", "[hyprland]") {
    Started started;
    started.sockets.refuse();
    started.start();
    CHECK(started.done);
    CHECK_FALSE(started.caps);
    CHECK_THAT(started.failure,
               Catch::Matchers::ContainsSubstring(testing::FakeHyprland::kRequests));
    CHECK_THAT(started.failure, Catch::Matchers::ContainsSubstring("refused"));
}

TEST_CASE("stopping drops the event stream", "[hyprland]") {
    Started started;
    started.start();
    REQUIRE(started.sockets.events_open());
    started.hyprland.stop();
    CHECK_FALSE(started.sockets.events_open());
}
