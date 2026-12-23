#include "lunebar/services/compositor/niri/events.hpp"
#include "lunebar/services/compositor/niri/requests.hpp"
#include "lunebar/services/compositor/niri/state.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>

using namespace lunebar;
using namespace lunebar::services;
using namespace lunebar::services::compositor;
using namespace lunebar::services::compositor::niri;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::StartsWith;

namespace {

WorkspaceInfo ws(std::uint64_t id, std::uint32_t idx, std::string output, bool active,
                 bool focused) {
    WorkspaceInfo info;
    info.id = id;
    info.idx = idx;
    info.output = std::move(output);
    info.is_active = active;
    info.is_focused = focused;
    return info;
}

WindowInfo win(std::uint64_t id, std::uint64_t workspace, bool focused) {
    WindowInfo info;
    info.id = id;
    info.workspace_id = workspace;
    info.is_focused = focused;
    return info;
}

// Two outputs: A has 1 (active, focused) and 2; B has 3 (active). Windows 5 on 1, 4 on 3.
State state() {
    State made;
    made.apply(event::WorkspacesChanged{
        {ws(3, 1, "B", true, false), ws(2, 2, "A", false, false), ws(1, 1, "A", true, true)}});
    made.apply(event::WindowsChanged{{win(5, 1, true), win(4, 3, false)}});
    return made;
}

std::vector<std::string> focused(const std::vector<Workspace>& list) {
    std::vector<std::string> ids;
    for (const auto& each : list) {
        if (each.focused) {
            ids.push_back(each.id);
        }
    }
    return ids;
}

Event event_of(std::string_view line) {
    const auto parsed = parse_line(line);
    REQUIRE(parsed);
    REQUIRE(*parsed);
    return **parsed;
}

// A line that isn't an error, and isn't an event Lunebar reads.
bool skipped(std::string_view line) {
    const auto parsed = parse_line(line);
    return parsed && !*parsed;
}

event::KeyboardLayoutsChanged layouts() {
    return {.names = {"US"}, .current_idx = 0};
}

} // namespace

TEST_CASE("known events parse and others are skipped", "[niri]") {
    CHECK(event_of(R"({"WindowFocusChanged":{"id":7}})") == Event(event::WindowFocusChanged{7}));
    CHECK(event_of(R"({"WindowFocusChanged":{"id":null}})") ==
          Event(event::WindowFocusChanged{std::nullopt}));
    CHECK(skipped(R"({"CastsChanged":{"casts":[]}})"));
    CHECK(skipped(R"({"Ok":"Handled"})"));
}

TEST_CASE("errors and malformed lines are errors", "[niri]") {
    CHECK(parse_line(R"({"Err":"no such action"})").error() == "no such action");
    CHECK_FALSE(parse_line("not json"));
    CHECK_THAT(parse_line(R"({"WindowClosed":{}})").error(), ContainsSubstring("WindowClosed"));
    CHECK_FALSE(parse_line(R"({"Err":3})"));
    CHECK(parse_line("{}").error() == "an object with no key");
}

TEST_CASE("a malformed event names itself, and an unknown one's content is skipped", "[niri]") {
    for (const auto* name : {"WorkspacesChanged", "WindowClosed", "OverviewOpenedOrClosed"}) {
        const auto error = parse_line(std::string(R"({")") + name + R"(":{"bad":1}})").error();
        CHECK_THAT(error, StartsWith(std::string("bad ") + name + ": "));
    }
    const auto* const unknown =
        R"({"ConfigLoaded":{"failed":false,"list":[1,{"a":null}]},"Extra":3})";
    CHECK(skipped(unknown));
}

TEST_CASE("windows parse from Niri 26.04", "[niri]") {
    const auto* const line =
        R"({"WindowOpenedOrChanged":{"window":{"id":61,"title":"t","app_id":"kitty",
            "pid":2,"workspace_id":1,"is_focused":false,"is_floating":false,"is_urgent":true,
            "layout":{"pos_in_scrolling_layout":[3,1],"tile_size":[1.0,2.0],"window_size":[1,2],
            "tile_pos_in_workspace_view":null,"window_offset_in_tile":[0.0,0.0]},
            "focus_timestamp":{"secs":1,"nanos":2}}}})";
    const auto parsed = std::get<event::WindowOpenedOrChanged>(event_of(line));
    CHECK(parsed.window.layout.pos_in_scrolling_layout ==
          std::pair<std::uint32_t, std::uint32_t>(3, 1));
    CHECK(parsed.window.is_urgent);
    CHECK(parsed.window.app_id == "kitty");
}

TEST_CASE("fields newer than the oldest Niri have defaults", "[niri]") {
    const auto* const line =
        R"({"WorkspacesChanged":{"workspaces":[{"id":1,"idx":1,"name":null,"output":null,
            "is_active":true,"is_focused":false}]}})";
    const auto parsed = std::get<event::WorkspacesChanged>(event_of(line));
    REQUIRE(parsed.workspaces.size() == 1);
    CHECK_FALSE(parsed.workspaces[0].is_urgent);
    CHECK_FALSE(parsed.workspaces[0].output);
}

TEST_CASE("the snapshot is ready after the whole of it, in any order", "[niri]") {
    State made;
    made.apply(event::WorkspacesChanged{});
    made.apply(event::WindowsChanged{});
    CHECK_FALSE(made.ready());
    made.apply(event::OverviewOpenedOrClosed{false});
    CHECK_FALSE(made.ready());
    made.apply(layouts());
    CHECK(made.ready());
}

TEST_CASE("changes before the window list don't count as it", "[niri]") {
    State made;
    made.apply(event::WorkspacesChanged{});
    made.apply(layouts());
    made.apply(event::OverviewOpenedOrClosed{false});
    made.apply(event::WindowOpenedOrChanged{win(1, 1, true)});
    made.apply(event::WindowClosed{1});
    made.apply(event::WindowFocusChanged{std::nullopt});
    CHECK_FALSE(made.ready());
}

TEST_CASE("workspaces sort by output then index", "[niri]") {
    const auto list = state().workspaces();
    REQUIRE(list.size() == 3);
    CHECK(list[0].id == "1");
    CHECK(list[1].id == "2");
    CHECK(list[2].id == "3");
}

TEST_CASE("activating moves active on its output, and focus if focused", "[niri]") {
    auto made = state();
    made.apply(event::WorkspaceActivated{2, false});
    auto list = made.workspaces();
    CHECK(std::vector{list[0].active, list[1].active, list[2].active} ==
          std::vector{false, true, true});
    CHECK(focused(list) == std::vector<std::string>{"1"});
    made.apply(event::WorkspaceActivated{3, true});
    CHECK(focused(made.workspaces()) == std::vector<std::string>{"3"});
    made.apply(event::WorkspaceActivated{99, true});
    CHECK(focused(made.workspaces()) == std::vector<std::string>{"3"});
}

TEST_CASE("windows take their workspace's output and sort by id", "[niri]") {
    const auto windows = state().windows();
    REQUIRE(windows.size() == 2);
    CHECK(windows[0].id == "4");
    CHECK(windows[1].id == "5");
    CHECK(windows[0].output == "B");
    CHECK(windows[1].workspace == "1");
    CHECK_FALSE(windows[0].fullscreen);
}

TEST_CASE("a newly focused window unfocuses the rest", "[niri]") {
    auto made = state();
    made.apply(event::WindowOpenedOrChanged{win(6, 1, true)});
    std::vector<Window> focused_windows;
    for (auto& each : made.windows()) {
        if (each.focused) {
            focused_windows.push_back(std::move(each));
        }
    }
    REQUIRE(focused_windows.size() == 1);
    CHECK(focused_windows[0].id == "6");
    made.apply(event::WindowOpenedOrChanged{win(6, 3, false)});
    REQUIRE(made.windows().size() == 3);
    CHECK(made.windows()[2].output == "B");
}

TEST_CASE("focus changes and closing", "[niri]") {
    auto made = state();
    made.apply(event::WindowFocusChanged{4});
    CHECK(made.windows()[0].focused);
    CHECK_FALSE(made.windows()[1].focused);
    made.apply(event::WindowFocusChanged{std::nullopt});
    CHECK(std::ranges::none_of(made.windows(), &Window::focused));
    made.apply(event::WindowClosed{4});
    CHECK(made.windows().size() == 1);
}

TEST_CASE("urgency on windows and workspaces", "[niri]") {
    auto made = state();
    made.apply(event::WindowUrgencyChanged{5, true});
    made.apply(event::WorkspaceUrgencyChanged{2, true});
    CHECK(made.windows()[1].urgent);
    CHECK(made.workspaces()[1].urgent);
}

TEST_CASE("layouts set columns", "[niri]") {
    auto made = state();
    event::WindowLayoutsChanged changed;
    changed.changes = {{5, Layout{.pos_in_scrolling_layout = std::pair(3U, 1U)}}, {99, Layout{}}};
    made.apply(changed);
    CHECK_FALSE(made.windows()[0].column);
    CHECK(made.windows()[1].column == 3);
}

TEST_CASE("keyboard layouts and overview", "[niri]") {
    State made;
    made.apply(event_of(
        R"({"KeyboardLayoutsChanged":{"keyboard_layouts":{"names":["US","DE"],"current_idx":0}}})"));
    CHECK(made.keyboard_layouts().current_name() == "US");
    made.apply(event::KeyboardLayoutSwitched{1});
    CHECK(made.keyboard_layouts().current_name() == "DE");
    made.apply(event::OverviewOpenedOrClosed{true});
    CHECK(made.overview());
}

TEST_CASE("commands become action lines", "[niri]") {
    CHECK(request(Command::focus_workspace("3")) ==
          "{\"Action\":{\"FocusWorkspace\":{\"reference\":{\"Id\":3}}}}\n");
    const auto line = request(Command::move_window("7", "2"));
    REQUIRE(line);
    const auto json = nlohmann::json::parse(*line);
    const auto& action = json.at("Action").at("MoveWindowToWorkspace");
    CHECK(action.at("window_id") == 7);
    CHECK(action.at("reference").at("Id") == 2);
    CHECK(action.at("focus") == false);
    CHECK_THAT(request(Command::set_keyboard_layout(1)).value(),
               ContainsSubstring(R"({"SwitchLayout":{"layout":{"Index":1}}})"));
    CHECK(request(Command::of(Command::Kind::NextKeyboardLayout)) ==
          "{\"Action\":{\"SwitchLayout\":{\"layout\":\"Next\"}}}\n");
    CHECK(request(Command::of(Command::Kind::ToggleOverview)) ==
          "{\"Action\":{\"ToggleOverview\":{}}}\n");
    CHECK(request(Command::of(Command::Kind::Quit)).value().contains("skip_confirmation"));
    CHECK(request(Command::close_window("9")).value().contains("CloseWindow"));
    CHECK(request(Command::focus_window("9")).value().contains("FocusWindow"));
    CHECK(
        request(Command::of(Command::Kind::PowerOffMonitors)).value().contains("PowerOffMonitors"));
}

TEST_CASE("ids that aren't Niri's are errors", "[niri]") {
    CHECK(request(Command::focus_window("x")).error() == "no such id: \"x\"");
    CHECK(request(Command::set_keyboard_layout(256)).error() == "no layout 256");
    CHECK_FALSE(request(Command::move_window("7", "two")));
    CHECK_FALSE(request(Command::focus_workspace("")));
}
