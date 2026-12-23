#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/bar_plan.hpp"
#include "lunebar/ui/bars.hpp"
#include "lunebar/ui/property_binder.hpp"
#include "lunebar/ui/weak_ref.hpp"
#include "lunebar/ui/widgets.hpp"

#include <glibmm/main.h>
#include <gtkmm/popover.h>
#include <gtkmm/window.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cmath>
#include <limits>

using namespace lunebar;
using Catch::Matchers::ContainsSubstring;
using contract::HostError;
using contract::Value;

namespace {

ui::PropertyBinder binder() {
    return ui::PropertyBinder([](std::uint32_t id) -> Gtk::Widget& {
        throw HostError::invalid("no widget " + std::to_string(id));
    });
}

Value numbers(std::initializer_list<double> list) {
    contract::ValueArray items;
    for (const double number : list) {
        items.emplace_back(number);
    }
    return Value::array(std::move(items));
}

constexpr double kInfinity = std::numeric_limits<double>::infinity();

// Lets the main loop deliver what GTK and the compositor have pending.
void settle() {
    for (int turn = 0; turn < 20; ++turn) {
        while (Glib::MainContext::get_default()->iteration(false)) {
        }
        g_usleep(5000);
    }
}

} // namespace

TEST_CASE("a graph is a LunebarGraph whose properties take plain values", "[ui][graph]") {
    const auto graph = ui::make_widget("graph");
    auto* const object = G_OBJECT(graph->gobj());
    CHECK(std::string(G_OBJECT_TYPE_NAME(object)) == "LunebarGraph");
    const auto props = binder();
    props.set(object, "values", numbers({1, 4, 2}));
    CHECK(props.get(object, "values") == numbers({1, 4, 2}));
    props.set(object, "kind", Value("area"));
    CHECK(props.get(object, "kind") == Value("area"));
    props.set(object, "smooth", Value(true));
    props.set(object, "min", Value(0.0));
    CHECK(props.get(object, "min") == Value(0.0));
    // Not finite is the widget's "none".
    props.set(object, "reference", Value(kInfinity));
    CHECK(props.get(object, "reference") == Value(kInfinity));
    // Until set, a range end and the reference are unset (NaN), not zero.
    CHECK(std::isnan(*props.get(object, "max").as_f64()));
}

TEST_CASE("a graph and its reference node are freed with its last reference", "[ui][graph]") {
    auto graph = ui::make_widget("graph");
    binder().set(G_OBJECT(graph->gobj()), "values", numbers({1, 2, 3}));
    const ui::WeakRef weak(*graph);
    GWeakRef node;
    g_weak_ref_init(&node, gtk_widget_get_first_child(GTK_WIDGET(graph->gobj())));
    REQUIRE(!weak.expired());
    graph.reset();
    CHECK(weak.expired());
    gpointer left = g_weak_ref_get(&node);
    CHECK(left == nullptr);
    if (left != nullptr) {
        g_object_unref(left);
    }
    g_weak_ref_clear(&node);
}

TEST_CASE("a graph's values must be a list of numbers, and its kind a known one", "[ui][graph]") {
    const auto graph = ui::make_widget("graph");
    auto* const object = G_OBJECT(graph->gobj());
    const auto props = binder();
    CHECK_THROWS_WITH(props.set(object, "values", Value("1,2")),
                      ContainsSubstring("a list of numbers"));
    CHECK_THROWS_WITH(props.set(object, "values", Value::array({Value("x")})),
                      ContainsSubstring("a list of numbers"));
    CHECK_THROWS_AS(props.set(object, "kind", Value("pie")), HostError);
}

TEST_CASE("a graph draws every kind, with and without values, in a shown window", "[ui][graph]") {
    Gtk::Window window;
    const auto graph = ui::make_widget("graph");
    auto* const object = G_OBJECT(graph->gobj());
    const auto props = binder();
    window.set_default_size(120, 40);
    window.set_child(*graph);
    window.present();
    for (const char* kind : {"line", "area", "bars"}) {
        for (const bool smooth : {false, true}) {
            props.set(object, "kind", Value(kind));
            props.set(object, "smooth", Value(smooth));
            props.set(object, "reference", Value(2.0));
            for (const auto& values : {numbers({}), numbers({3}), numbers({-1, 5, 2, 8})}) {
                props.set(object, "values", values);
                for (int turn = 0; turn < 3; ++turn) {
                    Glib::MainContext::get_default()->iteration(false);
                }
            }
        }
    }
    window.unset_child();
    window.destroy();
}

// A shown bar whose content is a box to hang dropdowns on.
struct ShownBar {
    static core::Placement placement() {
        core::Placement placement;
        placement.key = "main@x";
        placement.window.name = "main";
        const auto outputs = ui::describe_outputs();
        REQUIRE_FALSE(outputs.items().empty());
        placement.output = std::string(*outputs.items()[0].get("connector").as_str());
        return placement;
    }

    ShownBar() : bar(nullptr, placement(), ui::find_monitor(placement().output)) {
        bar.set_content(anchor.operator->());
        bar.show(true);
        settle();
    }
    ~ShownBar() { bar.set_content(nullptr); }

    ShownBar(const ShownBar&) = delete;
    ShownBar& operator=(const ShownBar&) = delete;

    [[nodiscard]] std::string_view keyboard_mode() { return ui::keyboard_mode_name(bar.window()); }

    ui::BarWindow bar;
    Glib::RefPtr<Gtk::Widget> anchor = ui::make_widget("box");
};

TEST_CASE("an entry asks its bar for keys only while it shows in a dropdown", "[ui][entry]") {
    ShownBar shown;
    CHECK(shown.keyboard_mode() == "none");
    for (const bool takes_keys : {false, true}) {
        const auto entry = ui::make_widget("entry", takes_keys);
        CHECK(std::string(G_OBJECT_TYPE_NAME(entry->gobj())) == "GtkEntry");
        const auto popover = ui::make_widget("popover");
        auto& dropdown = dynamic_cast<Gtk::Popover&>(*popover);
        dropdown.set_child(*entry);
        ui::place(*shown.anchor, *popover, nullptr);
        dropdown.popup();
        settle();
        CHECK(shown.keyboard_mode() == (takes_keys ? "on_demand" : "none"));
        dropdown.popdown();
        settle();
        CHECK(shown.keyboard_mode() == "none");
        dropdown.unparent();
    }
}

TEST_CASE("hiding one of two entries in an open dropdown keeps the keys", "[ui][entry]") {
    ShownBar shown;
    const auto first = ui::make_widget("entry", true);
    const auto second = ui::make_widget("entry", true);
    const auto page = ui::make_widget("box");
    ui::place(*page, *first, nullptr);
    ui::place(*page, *second, first.operator->());
    const auto popover = ui::make_widget("popover");
    auto& dropdown = dynamic_cast<Gtk::Popover&>(*popover);
    dropdown.set_child(*page);
    ui::place(*shown.anchor, *popover, nullptr);
    dropdown.popup();
    settle();
    CHECK(shown.keyboard_mode() == "on_demand");
    // Another page shows: one entry goes while the other stays.
    second->set_visible(false);
    settle();
    CHECK(shown.keyboard_mode() == "on_demand");
    first->set_visible(false);
    settle();
    CHECK(shown.keyboard_mode() == "none");
    dropdown.popdown();
    dropdown.unparent();
}
