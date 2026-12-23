#include "lunebar/services/compositor/service.hpp"

#include "../src/compositor_fake.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using contract::Value;
using namespace services::compositor;

namespace {

Value workspace(std::string id, bool focused) {
    return Value::object({{"id", Value(std::move(id))}, {"focused", Value(focused)}});
}

} // namespace

TEST_CASE("a test's plain objects are workspaces and windows", "[main][fakes]") {
    const auto snapshot = Value::object(
        {{"workspaces", Value::array({Value::object({{"id", Value("1")},
                                                     {"index", Value(static_cast<std::int64_t>(3))},
                                                     {"name", Value("web")},
                                                     {"active", Value(true)}}),
                                      workspace("2", false)})},
         {"windows", Value::array({Value::object({{"id", Value("w1")},
                                                  {"title", Value("term")},
                                                  {"workspace", Value("1")},
                                                  {"column", Value(static_cast<std::int64_t>(2))},
                                                  {"fullscreen", Value(true)}})})}});
    const auto workspaces = app::fake_workspaces_of(snapshot);
    REQUIRE(workspaces.size() == 2);
    CHECK(workspaces[0].index == 3);
    CHECK(workspaces[0].name == "web");
    CHECK(workspaces[0].active);
    CHECK(workspaces[1].index == 1);
    CHECK_FALSE(workspaces[1].name);
    const auto windows = app::fake_windows_of(snapshot);
    REQUIRE(windows.size() == 1);
    CHECK(windows[0].title == "term");
    CHECK(windows[0].workspace == "1");
    CHECK(windows[0].column == 2);
    CHECK(windows[0].fullscreen);
    CHECK(app::fake_workspaces_of(Value()).empty());
}

TEST_CASE("the compositor fake sets the capabilities and records commands", "[main][fakes]") {
    services::Registry registry;
    const auto compositor = std::make_shared<Compositor>(std::make_shared<NoBackend>());
    registry.add_always_on(CompositorService::make(compositor));
    app::CompositorFake fake(registry);
    fake.set(Value::object({{"caps", Value::array({Value("workspaces"), Value("nonsense")})},
                            {"workspaces", Value::array({workspace("4", true)})}}));
    CHECK(registry.caps() == services::Caps({services::Cap::Workspaces}));
    CHECK(compositor->name() == "fake");
    CHECK(compositor->workspaces().size() == 1);

    REQUIRE(compositor->run(Command::focus_workspace("4")));
    const auto requests = fake.take_requests();
    REQUIRE(requests.items().size() == 1);
    CHECK(requests.items()[0] == Value(R"(FocusWorkspace("4"))"));
    CHECK(fake.take_requests().items().empty());
    CHECK(fake.following().items().empty());
}
