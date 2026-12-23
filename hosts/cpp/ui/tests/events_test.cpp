#include "lunebar/contract/host_error.hpp"
#include "lunebar/ui/events.hpp"

#include <gtk/gtk.h>

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

using namespace lunebar;
using contract::Value;

namespace {

struct ButtonRef {
    ButtonRef() : widget(gtk_button_new()) { g_object_ref_sink(widget); }
    ~ButtonRef() { g_object_unref(widget); }
    ButtonRef(const ButtonRef&) = delete;
    ButtonRef& operator=(const ButtonRef&) = delete;

    GtkWidget* widget;
};

} // namespace

TEST_CASE("a handler can free its own connection while GTK delivers the event", "[ui][events]") {
    const ButtonRef button;
    std::unique_ptr<ui::Connection> connection;
    std::vector<std::string> seen;
    // What JS does when a click closes the popover that holds the click's own connection: the
    // connection, and the slot GTK is calling, go while the callback is still running.
    connection = ui::connect_event(button.widget, "clicked", [&](Value) {
        connection.reset();
        seen.emplace_back("freed");
    });
    g_signal_emit_by_name(button.widget, "clicked");
    g_signal_emit_by_name(button.widget, "clicked");
    CHECK(seen == std::vector<std::string>{"freed"});
}

TEST_CASE("a controller connection outlives the widget that disposed its controller",
          "[ui][events]") {
    const ButtonRef button;
    auto connection = ui::connect_event(button.widget, "hover", [](Value) {});
    // The widget drops its controllers as it is disposed (a window destroyed first).
    g_object_run_dispose(G_OBJECT(button.widget));
    CHECK_NOTHROW(connection.reset());
}

TEST_CASE("a signal connection outlives the dispose of its object", "[ui][events]") {
    const ButtonRef button;
    auto connection = ui::connect_event(button.widget, "clicked", [](Value) {});
    g_object_run_dispose(G_OBJECT(button.widget));
    CHECK_NOTHROW(connection.reset());
}

TEST_CASE("freeing a connection frees its handler and lets the widget go", "[ui][events]") {
    for (const char* event : {"clicked", "hover", "click"}) {
        CAPTURE(event);
        GtkWidget* button = g_object_ref_sink(gtk_button_new());
        GWeakRef weak_widget;
        g_weak_ref_init(&weak_widget, button);
        auto handler_state = std::make_shared<int>(0);
        const std::weak_ptr<int> weak_handler = handler_state;
        auto connection = ui::connect_event(button, event, [handler_state](Value) {});
        handler_state.reset();  // the handler's copy is the only one left
        g_object_unref(button); // the connection's own reference is what keeps the button now
        CHECK_FALSE(weak_handler.expired());
        connection.reset();
        CHECK(weak_handler.expired());
        gpointer left = g_weak_ref_get(&weak_widget);
        CHECK(left == nullptr);
        if (left != nullptr) {
            g_object_unref(left);
        }
        g_weak_ref_clear(&weak_widget);
    }
}

TEST_CASE("a controller goes with its connection, or with its widget", "[ui][events]") {
    SECTION("the connection freed first") {
        const ButtonRef button;
        GListModel* controllers = gtk_widget_observe_controllers(button.widget);
        const auto own = g_list_model_get_n_items(controllers); // a button's own gestures
        auto connection = ui::connect_event(button.widget, "hover", [](Value) {});
        CHECK(g_list_model_get_n_items(controllers) == own + 1);
        connection.reset();
        CHECK(g_list_model_get_n_items(controllers) == own);
        g_object_unref(controllers);
    }
    SECTION("the widget disposed first") {
        GtkWidget* button = g_object_ref_sink(gtk_button_new());
        GListModel* controllers = gtk_widget_observe_controllers(button);
        const auto own = g_list_model_get_n_items(controllers);
        auto connection = ui::connect_event(button, "hover", [](Value) {});
        GWeakRef weak_controller;
        gpointer controller = g_list_model_get_item(controllers, own); // ours was added last
        g_weak_ref_init(&weak_controller, controller);
        g_object_unref(controller);
        g_object_unref(controllers);
        g_object_run_dispose(G_OBJECT(button));
        g_object_unref(button);
        // The connection's reference alone holds the controller; dropping it frees it.
        connection.reset();
        gpointer left = g_weak_ref_get(&weak_controller);
        CHECK(left == nullptr);
        if (left != nullptr) {
            g_object_unref(left);
        }
        g_weak_ref_clear(&weak_controller);
    }
}
