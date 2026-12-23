#include "lunebar/services/compositor/generic/generic.hpp"
#include "lunebar/services/compositor/generic/toplevels.hpp"
#include "lunebar/services/compositor/generic/workspaces.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using namespace lunebar::services;
using namespace lunebar::services::compositor;
using namespace lunebar::services::compositor::generic;
using lunebar::platform::wayland::Global;
using lunebar::platform::wayland::Globals;

namespace {

Connectors connectors() {
    return {{10, "OUT-10"}, {11, "OUT-11"}};
}

// Two outputs (ids 10, 11), each with a group (1, 2); workspaces 3..=5.
Workspaces two_outputs() {
    Workspaces workspaces;
    for (const auto& [group, output] : {std::pair{1U, 10U}, std::pair{2U, 11U}}) {
        workspaces.group_created(group);
        workspaces.group_output(group, output, true);
    }
    struct Made {
        std::uint32_t handle;
        const char* name;
        std::uint32_t group;
    };
    for (const auto& made : {Made{3, "web", 1}, Made{4, "code", 2}, Made{5, "chat", 1}}) {
        workspaces.created(made.handle);
        workspaces.set_name(made.handle, made.name);
        workspaces.group_workspace(made.group, made.handle, true);
    }
    workspaces.set_state(3, kActive);
    workspaces.done();
    return workspaces;
}

Globals globals(std::initializer_list<std::string> interfaces) {
    std::vector<Global> all;
    std::uint32_t name = 0;
    for (const auto& interface : interfaces) {
        all.push_back({.name = ++name, .interface = interface, .version = 1});
    }
    return Globals(std::move(all));
}

Workspace workspace(const std::string& output, bool active) {
    Workspace made;
    made.output = output;
    made.active = active;
    return made;
}

} // namespace

TEST_CASE("a window appears on its first done", "[generic]") {
    Toplevels toplevels;
    toplevels.created(5);
    toplevels.set_title(5, "Inbox");
    toplevels.set_app_id(5, "thunderbird");
    toplevels.set_output(5, 10, true);
    CHECK(toplevels.list(connectors()).empty());
    toplevels.done(5);
    const auto list = toplevels.list(connectors());
    REQUIRE(list.size() == 1);
    CHECK(list[0].id == "1");
    CHECK(list[0].title == "Inbox");
    CHECK(list[0].app_id == "thunderbird");
    CHECK(list[0].output == "OUT-10");
    CHECK_FALSE(list[0].workspace);
    CHECK_FALSE(list[0].column);
}

TEST_CASE("states and changes wait for done", "[generic]") {
    Toplevels toplevels;
    toplevels.created(5);
    toplevels.done(5);
    toplevels.set_states(5, {kActivated, kFullscreen});
    CHECK_FALSE(toplevels.list(connectors())[0].focused);
    toplevels.done(5);
    CHECK(toplevels.list(connectors())[0].focused);
    CHECK(toplevels.list(connectors())[0].fullscreen);
}

TEST_CASE("an output that left is no longer the window's", "[generic]") {
    Toplevels toplevels;
    toplevels.created(5);
    toplevels.set_output(5, 10, true);
    toplevels.set_output(5, 11, true);
    toplevels.set_output(5, 10, false);
    toplevels.done(5);
    CHECK(toplevels.list(connectors())[0].output == "OUT-11");
}

TEST_CASE("an id finds its handle until the window closes", "[generic]") {
    Toplevels toplevels;
    toplevels.created(5);
    toplevels.created(8);
    CHECK(toplevels.handle_of("1") == 5);
    CHECK(toplevels.handle_of("2") == 8);
    CHECK_FALSE(toplevels.handle_of("3"));
    toplevels.closed(5);
    CHECK_FALSE(toplevels.handle_of("1"));
}

TEST_CASE("closed windows go and ids are not reused", "[generic]") {
    Toplevels toplevels;
    toplevels.created(5);
    toplevels.done(5);
    toplevels.closed(5);
    CHECK(toplevels.list(connectors()).empty());
    toplevels.created(5);
    toplevels.done(5);
    CHECK(toplevels.list(connectors())[0].id == "2");
}

TEST_CASE("an id finds its handle by the protocol's id, else the handle's", "[generic]") {
    auto workspaces = two_outputs();
    workspaces.set_id(4, "dev");
    workspaces.done();
    CHECK(workspaces.handle_of("dev") == 4);
    CHECK(workspaces.handle_of("3") == 3);
    CHECK_FALSE(workspaces.handle_of("4"));
}

TEST_CASE("workspaces list by output, then position", "[generic]") {
    const auto list = two_outputs().list(connectors());
    REQUIRE(list.size() == 3);
    CHECK(list[0].name == "web");
    CHECK(list[0].index == 1);
    CHECK(list[0].output == "OUT-10");
    CHECK(list[1].name == "chat");
    CHECK(list[1].index == 2);
    CHECK(list[2].name == "code");
    CHECK(list[2].index == 1);
    CHECK(list[2].output == "OUT-11");
    CHECK(list[0].active);
    CHECK_FALSE(list[1].active);
    // The handle stands in for a missing id.
    CHECK(list[0].id == "3");
}

TEST_CASE("workspace changes wait for done", "[generic]") {
    auto workspaces = two_outputs();
    workspaces.set_name(3, "mail");
    workspaces.removed(4);
    CHECK(workspaces.list(connectors()).size() == 3);
    CHECK(workspaces.list(connectors())[0].name == "web");
    workspaces.done();
    const auto list = workspaces.list(connectors());
    REQUIRE(list.size() == 2);
    CHECK(list[0].name == "mail");
}

TEST_CASE("coordinates order and hidden hide", "[generic]") {
    auto workspaces = two_outputs();
    workspaces.set_coordinates(3, {2});
    workspaces.set_coordinates(5, {1});
    workspaces.set_state(4, kHidden);
    workspaces.done();
    const auto list = workspaces.list(connectors());
    REQUIRE(list.size() == 2);
    CHECK(list[0].name == "chat");
    CHECK(list[1].index == 2);
}

TEST_CASE("ids, names, urgent and ungrouped", "[generic]") {
    Workspaces workspaces;
    workspaces.created(7);
    workspaces.set_id(7, "ws-a");
    workspaces.set_state(7, kUrgent);
    workspaces.done();
    const auto list = workspaces.list(connectors());
    REQUIRE(list.size() == 1);
    CHECK(list[0].id == "ws-a");
    CHECK_FALSE(list[0].name);
    CHECK_FALSE(list[0].output);
    CHECK(list[0].urgent);
}

TEST_CASE("a removed group's workspaces are ungrouped", "[generic]") {
    auto workspaces = two_outputs();
    workspaces.group_removed(2);
    workspaces.done();
    const auto list = workspaces.list(connectors());
    REQUIRE(list.size() == 3);
    CHECK(list[2].name == "code");
    CHECK_FALSE(list[2].output);
}

TEST_CASE("caps follow the globals", "[generic]") {
    CHECK(caps_from(globals({"wl_compositor"})) == Caps());
    // The output-power global gives nothing: generic can't send the command.
    CHECK(caps_from(globals({"ext_workspace_manager_v1", "zwlr_foreign_toplevel_manager_v1",
                             "wl_seat", "zwlr_output_power_manager_v1"})) ==
          Caps({Cap::Workspaces, Cap::Windows, Cap::Fullscreen}));
    // Windows can't be focused without a seat, so they aren't offered.
    CHECK(caps_from(globals({"ext_workspace_manager_v1", "zwlr_foreign_toplevel_manager_v1"})) ==
          Caps({Cap::Workspaces, Cap::Fullscreen}));
}

TEST_CASE("focus follows the focused window's output", "[generic]") {
    std::vector<Workspace> workspaces = {workspace("A", true), workspace("B", true),
                                         workspace("B", false)};
    Window window;
    window.output = "B";
    window.focused = true;
    mark_focused(workspaces, {window});
    CHECK_FALSE(workspaces[0].focused);
    CHECK(workspaces[1].focused);
    CHECK_FALSE(workspaces[2].focused);
}

TEST_CASE("without a focused window only a lone active workspace is focused", "[generic]") {
    std::vector<Workspace> one = {workspace("A", true), workspace("A", false)};
    mark_focused(one, {});
    CHECK(one[0].focused);
    CHECK_FALSE(one[1].focused);
    std::vector<Workspace> two = {workspace("A", true), workspace("B", true)};
    mark_focused(two, {Window()});
    CHECK_FALSE(two[0].focused);
    CHECK_FALSE(two[1].focused);
}

TEST_CASE("a focused window on no known output falls back to the lone active workspace",
          "[generic]") {
    std::vector<Workspace> one = {workspace("A", true)};
    Window window;
    window.focused = true;
    mark_focused(one, {window});
    CHECK(one[0].focused);
}

TEST_CASE("focus and close are supported, the rest are not", "[generic]") {
    CHECK(supported(Command::focus_workspace("1")));
    CHECK(supported(Command::focus_window("1")));
    CHECK(supported(Command::close_window("1")));
    CHECK_FALSE(supported(Command::move_window("1", "2")));
    CHECK_FALSE(supported(Command::of(Command::Kind::PowerOffMonitors)));
    CHECK_FALSE(supported(Command::of(Command::Kind::Quit)));
}

TEST_CASE("commands are errors, not silent", "[generic]") {
    testing::FakeScheduler scheduler;
    Generic generic(scheduler, [] { return Connectors(); });
    CHECK(generic.run(Command::of(Command::Kind::PowerOffMonitors)).error() ==
          "power_off_monitors isn't supported without a compositor backend");
    CHECK(generic.run(Command::focus_window("1")).error() == "the generic backend isn't running");
}
