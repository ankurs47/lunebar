#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/events.hpp"
#include "lunebar/ui/widgets.hpp"

#include "weak_ref.hpp"

#include <gtkmm/entry.h>
#include <gtkmm/eventcontrollermotion.h>

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

using namespace lunebar;
using contract::Value;

namespace {

using Owned = Glib::RefPtr<Gtk::Widget>;

// A widget as JS gets one: made by `make_widget`, whose one reference is already sunk, held on the
// wrapper `Glib::wrap` makes, which goes with the object.
Owned adopt(GtkWidget* made) {
    return Glib::make_refptr_for_instance(&ui::wrapped(made));
}

Owned made_button() {
    return adopt(ui::make_widget("button"));
}

// gtkmm has no `emit` on a signal proxy.
void click(Gtk::Widget& button) {
    g_signal_emit_by_name(button.gobj(), "clicked");
}

// The motion controller `hover` added: a button has none of its own.
Glib::RefPtr<Gtk::EventControllerMotion> motion_controller(Gtk::Widget& widget) {
    const auto controllers = widget.observe_controllers();
    for (guint i = 0; i < controllers->get_n_items(); ++i) {
        if (auto motion = controllers->get_typed_object<Gtk::EventControllerMotion>(i)) {
            return motion;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("a handler can free its own connection while GTK delivers the event", "[ui][events]") {
    const auto button = made_button();
    std::unique_ptr<ui::Connection> connection;
    std::vector<std::string> seen;
    // What JS does when a click closes the popover that holds the click's own connection: the
    // connection, and the slot GTK is calling, go while the callback is still running.
    connection = ui::connect_event(button->gobj(), "clicked", [&](Value) {
        connection.reset();
        seen.emplace_back("freed");
    });
    click(*button);
    click(*button);
    CHECK(seen == std::vector<std::string>{"freed"});
}

TEST_CASE("a controller connection outlives the widget that disposed its controller",
          "[ui][events]") {
    const auto button = made_button();
    auto connection = ui::connect_event(button->gobj(), "hover", [](Value) {});
    // The widget drops its controllers as it is disposed (a window destroyed first).
    g_object_run_dispose(G_OBJECT(button->gobj()));
    CHECK_NOTHROW(connection.reset());
}

TEST_CASE("a signal connection outlives the dispose of its object", "[ui][events]") {
    const auto button = made_button();
    auto connection = ui::connect_event(button->gobj(), "clicked", [](Value) {});
    g_object_run_dispose(G_OBJECT(button->gobj()));
    CHECK_NOTHROW(connection.reset());
}

TEST_CASE("freeing a connection frees its handler and lets the widget go", "[ui][events]") {
    for (const char* event : {"clicked", "hover", "click"}) {
        CAPTURE(event);
        auto button = made_button();
        const WeakRef weak_widget(button->gobj());
        auto handler_state = std::make_shared<int>(0);
        const std::weak_ptr<int> weak_handler = handler_state;
        auto connection = ui::connect_event(button->gobj(), event, [handler_state](Value) {});
        handler_state.reset(); // the handler's copy is the only one left
        button.reset();        // the connection's own reference is what keeps the button now
        CHECK_FALSE(weak_handler.expired());
        CHECK_FALSE(weak_widget.expired());
        connection.reset();
        CHECK(weak_handler.expired());
        CHECK(weak_widget.expired());
    }
}

TEST_CASE("a controller that outlives its connection has no handler left", "[ui][events]") {
    const auto button = made_button();
    auto connection = ui::connect_event(button->gobj(), "hover", [](Value) {});
    const auto controller = motion_controller(*button);
    REQUIRE(controller != nullptr);
    const auto enter = g_signal_lookup("enter", GTK_TYPE_EVENT_CONTROLLER_MOTION);
    CHECK(g_signal_has_handler_pending(controller->gobj(), enter, 0, TRUE) != FALSE);
    connection.reset();
    // Our reference is the only one now; a handler left on it would hold the freed slot.
    CHECK(g_signal_has_handler_pending(controller->gobj(), enter, 0, TRUE) == FALSE);
}

TEST_CASE("text and names with a NUL are refused before GTK reads them to the NUL",
          "[ui][events]") {
    // Not a primitive of `make_widget`, so a C constructor, sunk as `make_widget` does.
    const auto entry = adopt(GTK_WIDGET(g_object_ref_sink(gtk_entry_new())));
    const std::string with_nul("a\0b", 3);
    CHECK_THROWS_AS(ui::emit_event(entry->gobj(), "input", Value(with_nul)), contract::HostError);
    CHECK(dynamic_cast<Gtk::Entry&>(*entry).get_text().empty());

    const auto bar = adopt(ui::make_widget("level_bar"));
    const std::vector<Value> values{Value(with_nul), Value(0.5)};
    CHECK_THROWS_AS(
        ui::invoke_method(bar->gobj(), "add_offset_value", values,
                          [](std::uint32_t) { return static_cast<GtkWidget*>(nullptr); }),
        contract::HostError);
}

TEST_CASE("a controller goes with its connection, or with its widget", "[ui][events]") {
    SECTION("the connection freed first") {
        const auto button = made_button();
        const auto controllers = button->observe_controllers();
        const auto own = controllers->get_n_items(); // a button's own gestures
        auto connection = ui::connect_event(button->gobj(), "hover", [](Value) {});
        CHECK(controllers->get_n_items() == own + 1);
        connection.reset();
        CHECK(controllers->get_n_items() == own);
    }
    SECTION("the widget disposed first") {
        auto button = made_button();
        auto connection = ui::connect_event(button->gobj(), "hover", [](Value) {});
        auto controller = motion_controller(*button);
        REQUIRE(controller != nullptr);
        const WeakRef weak_controller(controller->gobj());
        controller.reset(); // the connection's reference is the one left
        g_object_run_dispose(G_OBJECT(button->gobj()));
        button.reset();
        // The connection's reference alone holds the controller; dropping it frees it.
        connection.reset();
        CHECK(weak_controller.expired());
    }
}
