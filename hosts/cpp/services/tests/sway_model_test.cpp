#include "lunebar/core/error.hpp"
#include "lunebar/services/compositor/sway/ipc.hpp"
#include "lunebar/services/compositor/sway/messages.hpp"
#include "lunebar/services/compositor/sway/requests.hpp"
#include "lunebar/services/compositor/sway/state.hpp"

#include "sway_fixture.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace lunebar;
using namespace lunebar::services::compositor;
using namespace lunebar::services::compositor::sway;

namespace {

State state() {
    State made;
    made.set(Snapshot::parse(testing::sway_replies()));
    return made;
}

std::optional<std::string> names(const std::string& id) {
    if (id == "4") {
        return "2: web";
    }
    if (id == "5") {
        return R"(say "hi")";
    }
    if (id == "6") {
        return R"(it's "x")";
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("frames split whole messages and keep the rest", "[sway]") {
    const auto bytes = frame(kGetTree, "{}") + frame(kModeEvent, R"({"change":"resize"})");
    Frames frames;
    CHECK(frames.push(std::string_view(bytes).substr(0, 5)).value().empty());
    const auto first = frames.push(std::string_view(bytes).substr(5, 15)).value();
    REQUIRE(first.size() == 1);
    CHECK(first[0] == Message{kGetTree, "{}"});
    const auto second = frames.push(std::string_view(bytes).substr(20)).value();
    REQUIRE(second.size() == 1);
    CHECK(second[0].kind == kModeEvent);
    CHECK(second[0].payload == R"({"change":"resize"})");
}

TEST_CASE("two messages in one read both come out", "[sway]") {
    Frames frames;
    CHECK(frames.push(frame(kGetTree, "a") + frame(kGetInputs, "b")).value().size() == 2);
}

TEST_CASE("a message without the header is an error", "[sway]") {
    Frames frames;
    CHECK_FALSE(frames.push("not an i3 message"));
}

TEST_CASE("mode and title events apply in place", "[sway]") {
    const auto mode = event_of({kModeEvent, R"({"change":"resize","pango_markup":true})"});
    CHECK(mode == Event(event::Mode{"resize"}));
    const auto title =
        event_of({kWindowEvent,
                  R"({"change":"title","container":{"id":5,"type":"con","name":"vim","pid":1}})"});
    CHECK(title == Event(event::Title{5, "vim"}));
}

TEST_CASE("other events need a snapshot and replies are not events", "[sway]") {
    const auto* const focus = R"({"change":"focus","container":{"id":5,"type":"con"}})";
    CHECK(event_of({kWindowEvent, focus}) == Event(event::Changed{}));
    CHECK(event_of({kEvent | 0U, "{}"}) == Event(event::Changed{}));
    CHECK(event_of({kModeEvent, "not json"}) == Event(event::Changed{}));
    CHECK_FALSE(event_of({kGetTree, "{}"}));
}

TEST_CASE("a command reply is its first error", "[sway]") {
    CHECK(outcome(R"([{"success":true},{"success":true}])"));
    CHECK(outcome(R"([{"success":true},{"success":false,"error":"No matching node."}])").error() ==
          "No matching node.");
    CHECK(outcome(R"([{"success":false}])").error() == "failed");
    CHECK_FALSE(outcome("nope"));
}

TEST_CASE("a snapshot needs all four replies and names the bad one", "[sway]") {
    auto replies = testing::sway_replies();
    replies[2] = "[1]";
    try {
        static_cast<void>(Snapshot::parse(replies));
        FAIL("a bad reply parsed");
    } catch (const core::Error& error) {
        CHECK_THAT(error.what(), Catch::Matchers::StartsWith("bad inputs"));
    }
    replies.pop_back();
    CHECK_THROWS_AS(Snapshot::parse(replies), core::Error);
}

TEST_CASE("workspaces are numbered on their output", "[sway]") {
    const auto workspaces = state().workspaces();
    REQUIRE(workspaces.size() == 3);
    CHECK(workspaces[0].id == "4");
    CHECK(workspaces[0].index == 1);
    CHECK(workspaces[0].output == "HEADLESS-1");
    CHECK(workspaces[0].active);
    CHECK(workspaces[0].focused);
    CHECK(workspaces[1].id == "6");
    CHECK(workspaces[1].index == 2);
    CHECK(workspaces[1].urgent);
    CHECK(workspaces[2].index == 1);
    CHECK(workspaces[2].output == "HEADLESS-2");
    CHECK(workspaces[2].name == "web");
}

TEST_CASE("windows come from the tree without the scratchpad", "[sway]") {
    const auto windows = state().windows();
    REQUIRE(windows.size() == 3);
    CHECK(windows[0].id == "5");
    CHECK(windows[1].id == "8");
    CHECK(windows[2].id == "11");
    CHECK(windows[0].app_id == "foot");
    CHECK(windows[0].title == "foot");
    CHECK(windows[0].workspace == "4");
    CHECK(windows[0].output == "HEADLESS-1");
    CHECK(windows[0].focused);
    CHECK_FALSE(windows[0].floating);
    // An Xwayland window is known by its class; a floating one floats.
    CHECK(windows[1].app_id == "Gimp");
    CHECK(windows[1].floating);
    CHECK(windows[1].fullscreen);
    CHECK(windows[2].urgent);
}

TEST_CASE("layouts, mode and workspace names", "[sway]") {
    const auto made = state();
    CHECK(made.keyboard_layouts().current_name() == "German");
    CHECK_FALSE(made.mode());
    CHECK(made.workspace_name("9") == "web");
    CHECK_FALSE(made.workspace_name("1"));
}

TEST_CASE("titles and modes apply in place", "[sway]") {
    auto made = state();
    CHECK(made.apply(event::Title{8, "new"}));
    CHECK(made.windows()[1].title == "new");
    CHECK(made.apply(event::Mode{"resize"}));
    CHECK(made.mode() == "resize");
    CHECK_FALSE(made.apply(event::Title{99, "gone"}));
    CHECK_FALSE(made.apply(event::Changed{}));
    CHECK_FALSE(State().apply(event::Mode{"resize"}));
}

TEST_CASE("workspaces are named and quoted", "[sway]") {
    CHECK(request(Command::focus_workspace("4"), names) ==
          R"(workspace --no-auto-back-and-forth "2: web")");
    CHECK(request(Command::move_window("7", "4"), names) ==
          R"([con_id=7] move --no-auto-back-and-forth container to workspace "2: web")");
}

TEST_CASE("a name with double quotes goes in single ones", "[sway]") {
    CHECK(request(Command::focus_workspace("5"), names) ==
          R"(workspace --no-auto-back-and-forth 'say "hi"')");
    CHECK(request(Command::focus_workspace("6"), names).error() ==
          R"(can't name workspace "it's "x"" in a sway command)");
}

TEST_CASE("windows go by con_id and the rest are plain commands", "[sway]") {
    CHECK(request(Command::close_window("7"), names) == "[con_id=7] kill");
    CHECK(request(Command::focus_window("7"), names) == "[con_id=7] focus");
    CHECK(request(Command::set_keyboard_layout(1), names) ==
          "input type:keyboard xkb_switch_layout 1");
    CHECK(request(Command::of(Command::Kind::NextKeyboardLayout), names) ==
          "input type:keyboard xkb_switch_layout next");
    CHECK(request(Command::of(Command::Kind::PowerOffMonitors), names) == "output * power off");
    CHECK(request(Command::of(Command::Kind::Quit), names) == "exit");
    CHECK(request(Command::of(Command::Kind::ToggleOverview), names).error() ==
          "sway has no overview");
}

TEST_CASE("ids that aren't Sway's are errors", "[sway]") {
    CHECK(request(Command::focus_workspace("9"), names).error() == R"(no such workspace: "9")");
    // An id is never spliced into a command as it is.
    CHECK(request(Command::focus_window("x] kill; ["), names).error() ==
          R"(no such id: "x] kill; [")");
}
