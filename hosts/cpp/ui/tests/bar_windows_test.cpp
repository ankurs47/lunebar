#include "lunebar/ui/bar_windows.hpp"
#include "lunebar/ui/widgets.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;

namespace {

core::Placement placement(const std::string& output, int height) {
    core::Placement placement;
    placement.key = "main@" + output;
    placement.output = output;
    placement.window.name = "main";
    placement.window.height = height;
    return placement;
}

// What the app does with a plan: closes the windows that go and opens the new ones.
void place(ui::BarWindows& windows, const std::vector<core::Placement>& wanted) {
    const auto plan = windows.plan(wanted);
    for (const auto& key : plan.remove) {
        windows.close(key);
    }
    for (const auto& placement : plan.create) {
        windows.open(placement);
    }
}

// The first output there is: the headless compositor has one.
std::string some_output() {
    const auto outputs = ui::describe_outputs();
    REQUIRE_FALSE(outputs.items().empty());
    return std::string(*outputs.items()[0].get("connector").as_str());
}

} // namespace

TEST_CASE("windows follow the placements, and a changed one is replaced", "[ui][bar_windows]") {
    ui::BarWindows windows(nullptr, [](const std::string&) {});
    const auto output = some_output();
    place(windows, {placement(output, 30)});
    const auto* first = windows.find("main@" + output);
    REQUIRE(first != nullptr);
    place(windows, {placement(output, 30)});
    CHECK(windows.find("main@" + output) == first);
    place(windows, {placement(output, 40)});
    CHECK(windows.find("main@" + output)->options().height == 40);
    place(windows, {});
    CHECK(windows.empty());
}

TEST_CASE("a placement on an output that is gone opens nothing", "[ui][bar_windows]") {
    ui::BarWindows windows(nullptr, [](const std::string&) {});
    place(windows, {placement("NOWHERE-9", 30)});
    CHECK(windows.empty());
}

TEST_CASE("a window wants content until it has some, and reports having it before it goes",
          "[ui][bar_windows]") {
    ui::BarWindows windows(nullptr, [](const std::string&) {});
    const auto output = some_output();
    place(windows, {placement(output, 30)});
    const auto wanting = windows.wanting_content();
    REQUIRE(wanting.size() == 1);
    CHECK(wanting[0].key == "main@" + output);
    CHECK(wanting[0].bar == "main");

    const auto label = ui::make_widget("label");
    CHECK(windows.set_content(wanting[0].key, *label));
    CHECK_FALSE(windows.set_content("nope", *label));
    CHECK(windows.wanting_content().empty());
    windows.forget_content();
    CHECK(windows.wanting_content().size() == 1);
    CHECK(windows.set_content(wanting[0].key, *label));
    CHECK(windows.has_content(wanting[0].key));
    place(windows, {});
    CHECK(windows.empty());
    ui::release(*label);
}

TEST_CASE("windows are shown unless hidden, or covered while they hide on fullscreen",
          "[ui][bar_windows]") {
    ui::BarWindows windows(nullptr, [](const std::string&) {});
    const auto output = some_output();
    auto wanted = placement(output, 30);
    wanted.window.hide_on_fullscreen = true;
    place(windows, {wanted});
    CHECK(windows.show({}, {}).empty());
    CHECK(windows.find(wanted.key)->shown());
    CHECK(windows.show({}, {output}) == std::vector<std::string>{wanted.key});
    CHECK_FALSE(windows.find(wanted.key)->shown());
    CHECK(windows.show({wanted.key}, {}) == std::vector<std::string>{wanted.key});
    CHECK(windows.show({}, {}).empty());
}
