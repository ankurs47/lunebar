#include "lunebar/core/error.hpp"
#include "lunebar/services/compositor/hyprland/events.hpp"
#include "lunebar/services/compositor/hyprland/messages.hpp"
#include "lunebar/services/compositor/hyprland/requests.hpp"
#include "lunebar/services/compositor/hyprland/state.hpp"

#include "hyprland_fixture.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>

using namespace lunebar;
using namespace lunebar::services;
using namespace lunebar::services::compositor;
using namespace lunebar::services::compositor::hyprland;
using Catch::Matchers::EndsWith;
using Catch::Matchers::StartsWith;

namespace {

State state_of_snapshot() {
    State state;
    state.set(Snapshot::parse(testing::hyprland_replies()));
    return state;
}

} // namespace

TEST_CASE("a snapshot parses from Hyprland 0.57", "[hyprland]") {
    const auto snapshot = Snapshot::parse(testing::hyprland_replies());
    CHECK(snapshot.monitors[0].name == "DP-1");
    CHECK(std::ranges::count_if(snapshot.workspaces, &WorkspaceInfo::special) == 1);
    CHECK(snapshot.clients[1].fullscreen());
    CHECK(snapshot.keyboard->layout == "us,de");
    CHECK(snapshot.active == "5653edaa7970");
    CHECK_FALSE(snapshot.submap);
}

TEST_CASE("a bad reply names its query", "[hyprland]") {
    auto replies = testing::hyprland_replies();
    replies[2] = "unknown request";
    try {
        static_cast<void>(Snapshot::parse(replies));
        FAIL("a bad reply parsed");
    } catch (const core::Error& error) {
        const std::string message = error.what();
        CHECK_THAT(message, StartsWith("j/clients: "));
        CHECK_THAT(message, EndsWith("unknown request"));
    }
    replies = testing::hyprland_replies();
    replies[1] = R"([{"id": 1}])";
    CHECK_THROWS_AS(Snapshot::parse(replies), core::Error);
    CHECK_THROWS_AS(Snapshot::parse(std::span(replies).first(3)), core::Error);
}

TEST_CASE("no focused window, and the old fullscreen flag", "[hyprland]") {
    auto replies = testing::hyprland_replies();
    replies[4] = "{}";
    CHECK_FALSE(Snapshot::parse(replies).active);
    replies[2] = R"([{"address": "0x1", "mapped": true, "hidden": false, "workspace": {"id": 1},
                      "monitor": 0, "class": "", "title": "", "floating": false,
                      "fullscreen": true}])";
    CHECK(Snapshot::parse(replies).clients[0].fullscreen());
}

TEST_CASE("a maximized window is not fullscreen", "[hyprland]") {
    Client client;
    client.fullscreen_flags = 1;
    CHECK_FALSE(client.fullscreen());
    client.fullscreen_flags = 2;
    CHECK(client.fullscreen());
    client.fullscreen_flags = 3;
    CHECK(client.fullscreen());
}

TEST_CASE("the config provider picks the dispatch syntax", "[hyprland]") {
    CHECK(lua_config(R"({"configProvider": "lua", "backend": "wayland"})"));
    CHECK_FALSE(lua_config(R"({"configProvider": "hyprlang"})"));
    CHECK_FALSE(lua_config("unknown request"));
}

TEST_CASE("the default submap is none", "[hyprland]") {
    CHECK_FALSE(submap_name("default"));
    CHECK_FALSE(submap_name(""));
    CHECK(submap_name("resize") == "resize");
    CHECK(id("0x5653") == "5653");
}

TEST_CASE("in-place events carry their change", "[hyprland]") {
    CHECK(parse_event("windowtitlev2>>5653edaa7970,a, b") ==
          Event(event::Title{.id = "5653edaa7970", .title = "a, b"}));
    CHECK(parse_event("activewindowv2>>") == Event(event::Focus{std::nullopt}));
    CHECK(parse_event("activewindowv2>>5653") == Event(event::Focus{"5653"}));
    CHECK(parse_event("urgent>>5653") == Event(event::Urgent{"5653"}));
    CHECK(parse_event("closewindow>>5653") == Event(event::Closed{"5653"}));
    CHECK(parse_event("submap>>resize") == Event(event::Submap{"resize"}));
    CHECK(parse_event("submap>>") == Event(event::Submap{std::nullopt}));
}

TEST_CASE("structural events are stale and the rest skipped", "[hyprland]") {
    CHECK(parse_event("openwindow>>5653,1,foot,foot") == Event(event::Stale{}));
    CHECK(parse_event("workspacev2>>2,2") == Event(event::Stale{}));
    CHECK_FALSE(parse_event("workspace>>2"));
    CHECK_FALSE(parse_event("activewindow>>foot,foot"));
    CHECK_FALSE(parse_event("not an event"));
    CHECK_FALSE(parse_event("windowtitlev2>>no-comma"));
}

TEST_CASE("workspaces are by output then index, specials left out", "[hyprland]") {
    const auto workspaces = state_of_snapshot().workspaces();
    REQUIRE(workspaces.size() == 3);
    CHECK(workspaces[0].id == "1");
    CHECK(workspaces[1].id == "3");
    // Named workspaces (negative ids) come last.
    CHECK(workspaces[2].id == "-1337");
    CHECK(workspaces[2].index == 3);
    CHECK(workspaces[0].index == 1);
    CHECK(workspaces[0].output == "DP-1");
    CHECK(workspaces[0].active);
    CHECK(workspaces[0].focused);
    CHECK_FALSE(workspaces[1].active);
    CHECK(workspaces[2].name == "web");
}

TEST_CASE("windows are in Hyprland's order, unmapped ones left out", "[hyprland]") {
    const auto windows = state_of_snapshot().windows();
    REQUIRE(windows.size() == 2);
    CHECK(windows[0].id == "5653edaa7970");
    CHECK(windows[0].app_id == "foot");
    CHECK(windows[0].focused);
    CHECK(windows[0].workspace == "1");
    CHECK(windows[0].output == "DP-1");
    CHECK(windows[1].floating);
    CHECK(windows[1].fullscreen);
    CHECK_FALSE(windows[1].focused);
}

TEST_CASE("the main keyboard's layouts are by configured name", "[hyprland]") {
    const auto layouts = state_of_snapshot().keyboard_layouts();
    CHECK(layouts.names == std::vector<std::string>{"us", "de"});
    CHECK(layouts.current_name() == "de");
    CHECK(State().keyboard_layouts().names.empty());
}

TEST_CASE("events apply in place to the snapshot", "[hyprland]") {
    auto state = state_of_snapshot();
    CHECK(state.apply(event::Title{.id = "5653edaa7970", .title = "vim"}));
    CHECK(state.windows()[0].title == "vim");
    CHECK(state.apply(event::Submap{"resize"}));
    CHECK(state.submap() == "resize");
    CHECK(state.apply(event::Focus{"5653eec7d490"}));
    CHECK(state.windows()[1].focused);
    CHECK_FALSE(state.windows()[0].focused);
    CHECK(state.apply(event::Closed{"5653eec7d490"}));
    CHECK(state.windows().size() == 1);
    CHECK_FALSE(state.apply(event::Stale{}));
}

TEST_CASE("urgency comes from events, until focus or close", "[hyprland]") {
    auto state = state_of_snapshot();
    CHECK(state.apply(event::Urgent{"5653eec7d490"}));
    CHECK(state.windows()[1].urgent);
    CHECK(state.workspaces()[1].urgent);
    CHECK_FALSE(state.workspaces()[0].urgent);
    CHECK(state.apply(event::Focus{"5653eec7d490"}));
    CHECK_FALSE(state.windows()[1].urgent);
    // Urgency before the window's snapshot is kept for it.
    CHECK(state.apply(event::Urgent{"5653edaa7970"}));
    CHECK(state.apply(event::Closed{"5653edaa7970"}));
    CHECK(state.windows().size() == 1);
}

TEST_CASE("without a snapshot nothing applies in place", "[hyprland]") {
    State state;
    CHECK_FALSE(state.ready());
    CHECK_FALSE(state.apply(event::Submap{"resize"}));
    CHECK(state.workspaces().empty());
    CHECK(state.windows().empty());
    CHECK_FALSE(state.submap());
}

TEST_CASE("commands in either syntax", "[hyprland]") {
    const auto both = [](const Command& command) {
        return std::pair(request(command, Syntax::Lua).value(),
                         request(command, Syntax::Hyprlang).value());
    };
    auto [lua, hyprlang] = both(Command::focus_workspace("3"));
    CHECK(lua == "dispatch hl.dsp.focus({ workspace = 3 })");
    CHECK(hyprlang == "dispatch workspace 3");
    std::tie(lua, hyprlang) = both(Command::move_window("5653", "2"));
    CHECK(
        lua ==
        R"(dispatch hl.dsp.window.move({ workspace = 2, window = "address:0x5653", follow = false }))");
    CHECK(hyprlang == "dispatch movetoworkspacesilent 2,address:0x5653");
    std::tie(lua, hyprlang) = both(Command::close_window("5653"));
    CHECK(lua == R"(dispatch hl.dsp.window.close({ window = "address:0x5653" }))");
    CHECK(hyprlang == "dispatch closewindow address:0x5653");
    std::tie(lua, hyprlang) = both(Command::focus_window("5653"));
    CHECK(lua == R"(dispatch hl.dsp.focus({ window = "address:0x5653" }))");
    CHECK(hyprlang == "dispatch focuswindow address:0x5653");
    CHECK(both(Command::of(Command::Kind::PowerOffMonitors)).first ==
          R"(dispatch hl.dsp.dpms({ action = "off" }))");
    CHECK(both(Command::of(Command::Kind::Quit)).second == "dispatch exit");
}

TEST_CASE("keyboard layouts switch the same way in both syntaxes", "[hyprland]") {
    for (const auto syntax : {Syntax::Lua, Syntax::Hyprlang}) {
        CHECK(request(Command::set_keyboard_layout(1), syntax) == "switchxkblayout current 1");
        CHECK(request(Command::of(Command::Kind::NextKeyboardLayout), syntax) ==
              "switchxkblayout current next");
        CHECK(request(Command::of(Command::Kind::ToggleOverview), syntax).error() ==
              "Hyprland has no overview");
    }
}

TEST_CASE("ids that aren't Hyprland's never reach a request", "[hyprland]") {
    const auto close = request(Command::close_window("\") os.exit() --"), Syntax::Lua);
    REQUIRE_FALSE(close);
    CHECK_THAT(close.error(), StartsWith("no such window"));
    const auto focus = request(Command::focus_workspace("1 })"), Syntax::Lua);
    REQUIRE_FALSE(focus);
    CHECK_THAT(focus.error(), StartsWith("no such workspace"));
    CHECK_FALSE(request(Command::focus_window(""), Syntax::Hyprlang));
    CHECK_FALSE(request(Command::move_window("5653", "x"), Syntax::Hyprlang));
}
