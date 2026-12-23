#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/compositor/compositor.hpp"
#include "lunebar/services/compositor/fake.hpp"
#include "lunebar/services/compositor/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"
#include "lunebar/testing/fake_socket_connector.hpp"

#include <catch2/catch_test_macros.hpp>

#include <map>

using namespace lunebar;
using namespace lunebar::services;
using namespace lunebar::services::compositor;
using contract::Value;
using namespace std::chrono_literals;

namespace {

core::Environment environment(std::map<std::string, std::string> variables) {
    return [variables = std::move(variables)](std::string_view name) -> std::optional<std::string> {
        const auto found = variables.find(std::string(name));
        return found != variables.end() ? std::optional(found->second) : std::nullopt;
    };
}

Workspace workspace(std::string id, bool focused = false, bool active = false) {
    Workspace made;
    made.id = std::move(id);
    made.index = 1;
    made.focused = focused;
    made.active = active;
    return made;
}

Window window(std::string id, std::optional<std::string> workspace_id = std::nullopt,
              std::optional<std::string> output = std::nullopt) {
    Window made;
    made.id = std::move(id);
    made.workspace = std::move(workspace_id);
    made.output = std::move(output);
    return made;
}

struct Faked {
    std::shared_ptr<Compositor> compositor =
        std::make_shared<Compositor>(std::make_shared<NoBackend>());
    std::shared_ptr<FakeBackend> backend = std::make_shared<FakeBackend>();

    void set(Caps caps, std::vector<Workspace> workspaces = {}, std::vector<Window> windows = {}) {
        compositor->fake(backend, caps, std::move(workspaces), std::move(windows));
    }
};

} // namespace

TEST_CASE("the backend is the named one, else the first socket set, else generic", "[compositor]") {
    CHECK(choose(environment({})) == "generic");
    const auto all = std::map<std::string, std::string>{
        {"SWAYSOCK", "/s"}, {"NIRI_SOCKET", "/n"}, {"HYPRLAND_INSTANCE_SIGNATURE", "x"}};
    CHECK(choose(environment(all)) == "hyprland");
    CHECK(choose(environment({{"SWAYSOCK", "/s"}, {"NIRI_SOCKET", "/n"}})) == "niri");
    CHECK(choose(environment({{"SWAYSOCK", "/s"}})) == "sway");
    auto named = all;
    named["LUNEBAR_BACKEND"] = "generic";
    CHECK(choose(environment(named)) == "generic");
    CHECK(choose(environment({{"LUNEBAR_BACKEND", ""}, {"SWAYSOCK", "/s"}})) == "sway");
}

TEST_CASE("the globals give blur, capture and stay awake", "[compositor]") {
    using platform::wayland::Globals;
    CHECK(caps_from_globals(Globals({{.name = 1, .interface = "wl_compositor", .version = 1}})) ==
          Caps());
    const auto all =
        Globals({{.name = 1, .interface = "ext_background_effect_manager_v1"},
                 {.name = 2, .interface = "ext_image_copy_capture_manager_v1"},
                 {.name = 3, .interface = "ext_foreign_toplevel_image_capture_source_manager_v1"},
                 {.name = 4, .interface = "zwp_idle_inhibit_manager_v1"}});
    CHECK(caps_from_globals(all) == Caps({Cap::Blur, Cap::WindowCapture, Cap::StayAwake}));
    CHECK(caps_from_globals(
              Globals({{.name = 2, .interface = "ext_image_copy_capture_manager_v1"}})) == Caps());
}

TEST_CASE("no capability holds without a started backend", "[compositor]") {
    const platform::wayland::Globals globals(
        {{.name = 4, .interface = "zwp_idle_inhibit_manager_v1"}});
    CHECK(available(std::nullopt, globals, "").caps == Caps());
    const auto started = available(Caps({Cap::Workspaces}), globals, "-workspaces, -nonsense");
    CHECK(started.caps == Caps({Cap::StayAwake}));
    REQUIRE(started.problems.size() == 1);
}

TEST_CASE("lists need their capabilities", "[compositor]") {
    Faked faked;
    auto fullscreen = window("w1", "1", "DP-1");
    fullscreen.fullscreen = true;
    fullscreen.urgent = true;
    fullscreen.column = 2;
    faked.set(Caps(), {workspace("1")}, {fullscreen});
    CHECK(faked.compositor->workspaces().empty());
    CHECK(faked.compositor->windows().empty());
    CHECK(faked.compositor->fullscreen_outputs().empty());

    faked.set(Caps({Cap::Workspaces, Cap::Windows}), {workspace("1")}, {fullscreen});
    CHECK(faked.compositor->workspaces().size() == 1);
    const auto windows = faked.compositor->windows();
    REQUIRE(windows.size() == 1);
    CHECK_FALSE(windows[0].fullscreen);
    CHECK_FALSE(windows[0].urgent);
    CHECK_FALSE(windows[0].column);
    CHECK_FALSE(windows[0].workspace);
}

TEST_CASE("fullscreen outputs need no window list", "[compositor]") {
    Faked faked;
    auto on_shown = window("a", "1", "DP-1");
    on_shown.fullscreen = true;
    auto on_hidden = window("b", "2", "DP-2");
    on_hidden.fullscreen = true;
    faked.set(Caps({Cap::Workspaces, Cap::Fullscreen, Cap::WindowWorkspaces}),
              {workspace("1", true, true), workspace("2")}, {on_shown, on_hidden});
    CHECK(faked.compositor->fullscreen_outputs() == std::set<std::string>{"DP-1"});
    CHECK(faked.compositor->windows().empty());

    // Without window workspaces, the focused window is the one shown.
    on_hidden.focused = true;
    faked.set(Caps({Cap::Fullscreen}), {}, {on_shown, on_hidden});
    CHECK(faked.compositor->fullscreen_outputs() == std::set<std::string>{"DP-2"});
}

TEST_CASE("layouts, overview and mode need their capabilities", "[compositor]") {
    Faked faked;
    Lists lists;
    lists.keyboard_layouts = {.names = {"us", "de"}, .current = 1};
    lists.mode = "resize";
    lists.overview = true;
    faked.compositor->set_for_test(lists, Caps());
    CHECK(faked.compositor->keyboard_layouts().names.empty());
    CHECK_FALSE(faked.compositor->mode());
    CHECK_FALSE(faked.compositor->overview());
    faked.compositor->set_for_test(lists, Caps({Cap::KeyboardLayout, Cap::Modes, Cap::Overview}));
    CHECK(faked.compositor->keyboard_layouts().current_name() == "de");
    CHECK(faked.compositor->mode() == "resize");
    CHECK(faked.compositor->overview());
}

TEST_CASE("a command runs when the backend has its capability", "[compositor]") {
    Faked faked;
    faked.set(Caps({Cap::Workspaces}));
    CHECK(faked.compositor->run(Command::focus_workspace("3")));
    const auto refused = faked.compositor->run(Command::of(Command::Kind::ToggleOverview));
    REQUIRE_FALSE(refused);
    CHECK(refused.error() == "compositor: toggle_overview needs caps.overview");
    CHECK(faked.backend->take_commands() == std::vector{Command::focus_workspace("3")});
    CHECK(faked.backend->take_commands().empty());
}

TEST_CASE("the service publishes the lists and the focused items", "[compositor]") {
    Faked faked;
    faked.set(Caps({Cap::Workspaces}), {workspace("1"), workspace("2", true)});
    const auto service = CompositorService::make(faked.compositor);
    const auto values = service->published()->values();
    CHECK(values.get("focused_workspace") == Value("2"));
    CHECK(values.get("focused_window") == Value());
    REQUIRE(values.get("workspaces").as_array());
    CHECK(values.get("workspaces").as_array()->size() == 2);
    CHECK(values.get("name") == Value("fake"));
}

TEST_CASE("the follower hears each snapshot, after the service republished", "[compositor]") {
    Faked faked;
    faked.set(Caps({Cap::Workspaces}));
    const auto service = CompositorService::make(faked.compositor);
    int heard = 0;
    service->follow([&] { ++heard; });
    faked.set(Caps({Cap::Workspaces}), {workspace("1", true)});
    CHECK(heard == 1);
    CHECK(service->published()->values().get("focused_workspace") == Value("1"));
}

TEST_CASE("methods run commands and check their arguments", "[compositor]") {
    Faked faked;
    faked.set(Caps({Cap::Workspaces}));
    const auto service = CompositorService::make(faked.compositor);
    const std::vector<Value> three{Value("3")};
    CHECK(service->call("focus_workspace", three) == Value());
    CHECK(faked.backend->take_commands() == std::vector{Command::focus_workspace("3")});
    CHECK_THROWS_AS(service->call("focus_workspace", {}), contract::HostError);
    CHECK_THROWS_AS(service->call("nope", {}), contract::HostError);
    // Without caps.windows, the compositor refuses.
    CHECK_THROWS_AS(service->call("focus_window", three), contract::HostError);
    const std::vector<Value> negative{Value(static_cast<std::int64_t>(-1))};
    CHECK_THROWS_AS(service->call("set_keyboard_layout_index", negative), contract::HostError);
    CHECK(faked.backend->take_commands().empty());
}

TEST_CASE("commands read back as text", "[compositor]") {
    CHECK(Command::focus_workspace("4").describe() == R"(FocusWorkspace("4"))");
    CHECK(Command::close_window("w1").describe() == R"(CloseWindow("w1"))");
    CHECK(Command::move_window("w", "2").describe() ==
          R"(MoveWindow { window: "w", workspace: "2" })");
    CHECK(Command::set_keyboard_layout(1).describe() == "SetKeyboardLayout(1)");
    CHECK(Command::of(Command::Kind::Quit).describe() == "Quit");
}

TEST_CASE("a compositor is made over the named backend, generic when there is none",
          "[compositor]") {
    testing::FakeScheduler scheduler;
    testing::FakeSocketConnector sockets;
    const auto named = [&](std::string_view name) {
        return make_compositor(name, environment({}), scheduler, sockets,
                               [] { return generic::Connectors{}; })
            ->name();
    };
    CHECK(named("hyprland") == "hyprland");
    CHECK(named("niri") == "niri");
    CHECK(named("sway") == "sway");
    CHECK(named("generic") == "generic");
    CHECK(named("kde") == "generic");
}
