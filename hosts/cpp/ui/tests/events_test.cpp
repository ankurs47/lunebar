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
