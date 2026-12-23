#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/bars.hpp"
#include "lunebar/ui/wayland.hpp"
#include "lunebar/ui/weak_ref.hpp"
#include "lunebar/ui/widgets.hpp"

#include <gtk4-layer-shell.h>

#include <catch2/catch_test_macros.hpp>

#include <optional>

using namespace lunebar;
using contract::HostError;
using contract::Value;

namespace {

Value window_value() {
    return Value::object({{"name", Value("main")},
                          {"position", Value("bottom")},
                          {"layer", Value("overlay")},
                          {"height", Value(std::int64_t{30})},
                          {"exclusive", Value(false)},
                          {"namespace", Value("x")},
                          {"classes", Value::array({Value("bar"), Value("main")})},
                          {"margin", Value::object({{"top", Value(std::int64_t{4})},
                                                    {"left", Value(std::int64_t{8})}})},
                          {"hide_on_fullscreen", Value(true)}});
}

Value placement_value() {
    return Value::object(
        {{"key", Value("main@DP-1")}, {"output", Value("DP-1")}, {"window", window_value()}});
}

core::Placement placement_on(const std::string& output) {
    core::Placement placement;
    placement.key = "main@" + output;
    placement.output = output;
    placement.window.name = "main";
    placement.window.height = 30;
    placement.window.classes = {"bar", "main"};
    placement.window.margin = {4, 0, 0, 8};
    return placement;
}

// A label as JS builds one, with the one reference the caller owns.
Glib::RefPtr<Gtk::Widget> owned_label() {
    return ui::make_widget("label");
}

// The first output there is: the headless compositor has one.
Glib::RefPtr<Gdk::Monitor> some_monitor() {
    const auto outputs = ui::describe_outputs();
    REQUIRE_FALSE(outputs.items().empty());
    return ui::find_monitor(*outputs.items()[0].get("connector").as_str());
}

} // namespace

TEST_CASE("each output's connector is named by its wl_output id", "[ui][bars]") {
    const auto connectors = ui::wayland_connectors();
    const auto outputs = ui::describe_outputs();
    REQUIRE_FALSE(outputs.items().empty());
    REQUIRE(connectors.size() == outputs.items().size());
    for (const auto& output : outputs.items()) {
        const auto connector = *output.get("connector").as_str();
        CHECK(std::ranges::any_of(connectors, [&](const auto& entry) {
            return entry.second == connector && entry.first != 0;
        }));
    }
}

TEST_CASE("the Wayland display and layer shell are there", "[ui][bars]") {
    CHECK(ui::wayland_display() != nullptr);
    CHECK(ui::layer_shell_supported());
}

TEST_CASE("a placement is read from what the JS layer sends", "[ui][bars]") {
    const auto placement = ui::placement_from_value(placement_value());
    CHECK(placement.key == "main@DP-1");
    CHECK(placement.output == "DP-1");
    CHECK(placement.window.name == "main");
    CHECK(placement.window.bottom);
    CHECK_FALSE(placement.window.exclusive);
    CHECK(placement.window.hide_on_fullscreen);
    CHECK(placement.window.layer == core::BarLayer::Overlay);
    CHECK(placement.window.height == 30);
    CHECK(placement.window.namespace_name == "x");
    CHECK(placement.window.classes == std::vector<std::string>{"bar", "main"});
    CHECK(placement.window.margin == std::array<int, 4>{4, 0, 0, 8});
}

TEST_CASE("a placement with no key, output or window name is a TypeError", "[ui][bars]") {
    CHECK_THROWS_AS(ui::placement_from_value(Value()), HostError);
    CHECK_THROWS_AS(ui::placement_from_value(Value::object({{"key", Value("k")}})), HostError);
    CHECK_THROWS_AS(
        ui::placement_from_value(Value::object({{"key", Value("k")}, {"output", Value("o")}})),
        HostError);
    const auto minimal = ui::placement_from_value(
        Value::object({{"key", Value("k")},
                       {"output", Value("o")},
                       {"window", Value::object({{"name", Value("n")}})}}));
    CHECK(minimal.window.layer == core::BarLayer::Top);
    CHECK(minimal.window.exclusive);
    CHECK(minimal.window.namespace_name == "lunebar");
}

TEST_CASE("outputs are described by their fields, or just their connector when gone",
          "[ui][bars]") {
    const auto outputs = ui::describe_outputs();
    REQUIRE_FALSE(outputs.items().empty());
    const auto connector = std::string(*outputs.items()[0].get("connector").as_str());
    CHECK_FALSE(connector.empty());
    CHECK(ui::describe_output(connector).get("make").as_str().has_value());
    const auto gone = ui::describe_output("NOPE-9");
    CHECK(gone.get("connector").as_str() == "NOPE-9");
    CHECK_FALSE(gone.get("make").as_str().has_value());
    CHECK(ui::find_monitor("NOPE-9") == nullptr);
    CHECK(ui::find_monitor("") == nullptr);
}

TEST_CASE("an output is labelled by its name when known", "[ui][bars]") {
    const auto full = Value::object(
        {{"connector", Value("DP-3")}, {"make", Value("Dell Inc.")}, {"model", Value("U2723QE")}});
    CHECK(ui::output_label(full) == "DP-3 (Dell Inc. U2723QE)");
    CHECK(ui::output_label(Value::object({{"connector", Value("HEADLESS-1")}})) == "HEADLESS-1");
}

TEST_CASE("a bar window is a layer surface anchored across its edge", "[ui][bars]") {
    const auto monitor = some_monitor();
    auto placement = placement_on("any");
    placement.window.bottom = true;
    placement.window.namespace_name = "lunebar-test";
    const ui::BarWindow bar(nullptr, placement, monitor);
    GtkWindow* window = bar.window().gobj();
    CHECK(gtk_layer_is_layer_window(window));
    CHECK(std::string(gtk_layer_get_namespace(window)) == "lunebar-test");
    CHECK(gtk_layer_get_anchor(window, GTK_LAYER_SHELL_EDGE_BOTTOM));
    CHECK_FALSE(gtk_layer_get_anchor(window, GTK_LAYER_SHELL_EDGE_TOP));
    CHECK(gtk_layer_get_anchor(window, GTK_LAYER_SHELL_EDGE_LEFT));
    CHECK(gtk_layer_get_anchor(window, GTK_LAYER_SHELL_EDGE_RIGHT));
    CHECK(gtk_layer_get_margin(window, GTK_LAYER_SHELL_EDGE_TOP) == 4);
    CHECK(gtk_layer_get_margin(window, GTK_LAYER_SHELL_EDGE_LEFT) == 8);
    CHECK(gtk_layer_get_layer(window) == GTK_LAYER_SHELL_LAYER_TOP);
    CHECK(gtk_layer_auto_exclusive_zone_is_enabled(window));
    CHECK(bar.window().has_css_class("main"));
    int width = 0;
    int height = 0;
    bar.window().get_default_size(width, height);
    CHECK(height == 30);
    CHECK_FALSE(bar.shown());
}

TEST_CASE("a bar without a height or exclusivity asks for the least", "[ui][bars]") {
    auto placement = placement_on("any");
    placement.window.height = 0;
    placement.window.exclusive = false;
    const ui::BarWindow bar(nullptr, placement, some_monitor());
    int width = 0;
    int height = 0;
    bar.window().get_default_size(width, height);
    CHECK(height == 1);
    CHECK_FALSE(gtk_layer_auto_exclusive_zone_is_enabled(bar.window().gobj()));
    CHECK(gtk_layer_get_exclusive_zone(bar.window().gobj()) == 0);
}

TEST_CASE("a bar window is shown and hidden, and holds its content", "[ui][bars]") {
    ui::BarWindow bar(nullptr, placement_on("any"), some_monitor());
    bar.show(true);
    CHECK(bar.shown());
    bar.show(true);
    bar.show(false);
    CHECK_FALSE(bar.shown());
    CHECK_FALSE(bar.has_content());

    const auto content = owned_label();
    bar.set_content(content.get());
    CHECK(bar.has_content());
    CHECK(bar.window().get_child() == content.get());
    bar.set_content(content.get()); // the same widget again: nothing to do, and nothing lost
    CHECK(bar.window().get_child() == content.get());
    bar.set_content(nullptr);
    CHECK_FALSE(bar.has_content());
    CHECK(bar.window().get_child() == nullptr);
}

TEST_CASE("a bar window outlives GTK destroying it, and is freed with the bar", "[ui][bars]") {
    std::optional<ui::WeakRef<Gtk::Window>> weak;
    {
        ui::BarWindow bar(nullptr, placement_on("any"), some_monitor());
        weak.emplace(bar.window());
        // As when the compositor closes the surface: GTK drops its own reference.
        bar.window().destroy();
        CHECK_FALSE(bar.shown());
    }
    CHECK(weak->expired());
}

TEST_CASE("discarding a bar window frees its content", "[ui][bars]") {
    auto content = owned_label();
    const ui::WeakRef weak(*content);
    {
        ui::BarWindow bar(nullptr, placement_on("any"), some_monitor());
        bar.set_content(content.get());
        content.reset(); // the window's reference is the one left
    }
    CHECK(weak.expired());
}
