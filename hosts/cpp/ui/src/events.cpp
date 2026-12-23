#include "lunebar/ui/events.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/ui/property_binder.hpp"

#include <gtk/gtk.h>

#include <algorithm>
#include <format>
#include <memory>

namespace lunebar::ui {

using contract::HostError;
using contract::Value;

namespace {

/// What a GTK callback is handed: the sink, which lives as long as the connection.
struct Slot : std::enable_shared_from_this<Slot> {
    explicit Slot(EventSink sink) : send(std::move(sink)) {}

    EventSink send;

    // GTK callbacks are C: nothing may unwind into them.
    void report(Value value) noexcept {
        // JS can free this connection from inside the handler (a click that closes its own
        // popover); the slot stays until the handler returns.
        const auto keep = weak_from_this().lock();
        try {
            send(std::move(value));
        } catch (const std::exception& error) {
            core::log_error("widgets", "an event handler failed: {}", error.what());
        } catch (...) {
            core::log_error("widgets", "an event handler failed");
        }
    }
};

void require_kind(GtkWidget* widget, GType type, std::string_view what, std::string_view event) {
    if (!G_TYPE_CHECK_INSTANCE_TYPE(widget, type)) {
        throw HostError::invalid(std::format("{}: not a {}", event, what));
    }
}

/// Ties `slot` to the signal handler `id` on `object` (a ref is held), so dropping the connection
/// disconnects before the slot goes.
std::unique_ptr<Connection> signal_connection(gpointer object, gulong id,
                                              std::shared_ptr<Slot> slot) {
    g_object_ref(object);
    return std::make_unique<Connection>([object, id, slot = std::move(slot)] {
        // A disposed object has dropped its handlers already.
        if (g_signal_handler_is_connected(object, id) != FALSE) {
            g_signal_handler_disconnect(object, id);
        }
        g_object_unref(object);
    });
}

// The widget owns its controller, and disposing the widget (a window destroyed before this
// connection is freed) drops it: a ref of our own keeps the pointer valid to check.
std::unique_ptr<Connection> controller_connection(GtkWidget* widget, GtkEventController* controller,
                                                  std::shared_ptr<Slot> slot) {
    g_object_ref(widget);
    g_object_ref(controller);
    gtk_widget_add_controller(widget, controller);
    return std::make_unique<Connection>([widget, controller, slot = std::move(slot)] {
        // The handlers hold the slot as raw data and the slot goes with this connection, while the
        // controller may live on (another reference, or a signal still being delivered).
        g_signal_handlers_disconnect_by_data(controller, slot.get());
        if (gtk_event_controller_get_widget(controller) == widget) {
            gtk_widget_remove_controller(widget, controller);
        }
        g_object_unref(controller);
        g_object_unref(widget);
    });
}

std::shared_ptr<Slot> slot_for(EventSink send) {
    return std::make_shared<Slot>(std::move(send));
}

void on_notify(GObject* /*unused*/, GParamSpec* /*unused*/, gpointer data) {
    static_cast<Slot*>(data)->report(Value());
}

void on_clicked(GtkButton* /*unused*/, gpointer data) {
    static_cast<Slot*>(data)->report(Value());
}

gboolean on_change_value(GtkRange* range, GtkScrollType /*unused*/, double value, gpointer data) {
    auto* const adjustment = gtk_range_get_adjustment(range);
    const auto lower = gtk_adjustment_get_lower(adjustment);
    const auto top = std::max(lower, gtk_adjustment_get_upper(adjustment) -
                                         gtk_adjustment_get_page_size(adjustment));
    static_cast<Slot*>(data)->report(Value(std::clamp(value, lower, top)));
    return FALSE;
}

// Setting `state` then `active` from JS asks for the state it already has: not a toggle.
gboolean on_state_set(GtkSwitch* toggle, gboolean state, gpointer data) {
    if ((state != FALSE) != (gtk_switch_get_state(toggle) != FALSE)) {
        static_cast<Slot*>(data)->report(Value(state != FALSE));
    }
    return TRUE;
}

void on_changed(GtkEditable* editable, gpointer data) {
    static_cast<Slot*>(data)->report(Value(std::string(gtk_editable_get_text(editable))));
}

void on_activate(GtkEntry* entry, gpointer data) {
    static_cast<Slot*>(data)->report(
        Value(std::string(gtk_editable_get_text(GTK_EDITABLE(entry)))));
}

/// The events that are a widget's own signals; null for the rest.
std::unique_ptr<Connection> connect_signal(GtkWidget* widget, std::string_view event,
                                           EventSink& send) {
    const auto connect = [&](GCallback callback, const char* signal) {
        auto slot = slot_for(std::move(send));
        const auto id = g_signal_connect(widget, signal, callback, slot.get());
        return signal_connection(widget, id, std::move(slot));
    };
    if (event == "clicked") {
        require_kind(widget, GTK_TYPE_BUTTON, "button", event);
        return connect(G_CALLBACK(on_clicked), "clicked");
    }
    if (event == "change") {
        require_kind(widget, GTK_TYPE_RANGE, "scale", event);
        return connect(G_CALLBACK(on_change_value), "change-value");
    }
    if (event == "toggle") {
        require_kind(widget, GTK_TYPE_SWITCH, "switch", event);
        return connect(G_CALLBACK(on_state_set), "state-set");
    }
    if (event == "input") {
        require_kind(widget, GTK_TYPE_ENTRY, "entry", event);
        return connect(G_CALLBACK(on_changed), "changed");
    }
    if (event == "submit") {
        require_kind(widget, GTK_TYPE_ENTRY, "entry", event);
        return connect(G_CALLBACK(on_activate), "activate");
    }
    return nullptr;
}

void on_released(GtkGestureClick* gesture, int /*unused*/, double x, double y, gpointer data) {
    auto* slot = static_cast<Slot*>(data);
    auto* const widget = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
    if (widget != nullptr && gtk_widget_contains(widget, x, y) != FALSE) {
        slot->report(Value(static_cast<std::int64_t>(
            gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture)))));
    }
}

gboolean on_scroll(GtkEventControllerScroll* /*unused*/, double dx, double dy, gpointer data) {
    static_cast<Slot*>(data)->report(Value::object({{"dx", dx}, {"dy", dy}}));
    return TRUE;
}

void on_enter(GtkEventControllerMotion* /*unused*/, double /*unused*/, double /*unused*/,
              gpointer data) {
    static_cast<Slot*>(data)->report(Value(true));
}

void on_leave(GtkEventControllerMotion* /*unused*/, gpointer data) {
    static_cast<Slot*>(data)->report(Value(false));
}

gboolean on_hold_event(GtkEventControllerLegacy* /*unused*/, GdkEvent* event, gpointer data) {
    auto* slot = static_cast<Slot*>(data);
    switch (gdk_event_get_event_type(event)) {
    case GDK_BUTTON_PRESS:
    case GDK_TOUCH_BEGIN:
        slot->report(Value(true));
        break;
    case GDK_BUTTON_RELEASE:
    case GDK_TOUCH_END:
    case GDK_TOUCH_CANCEL:
    // A drag cut short (a popover closing, another grab) ends the hold too.
    case GDK_GRAB_BROKEN:
        slot->report(Value(false));
        break;
    default:
        break;
    }
    return FALSE;
}

std::unique_ptr<Connection> connect_controller(GtkWidget* widget, std::string_view event,
                                               EventSink send) {
    auto slot = slot_for(std::move(send));
    auto* const data = slot.get();
    GtkEventController* controller = nullptr;
    if (event == "click") {
        auto* const gesture = gtk_gesture_click_new();
        gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gesture), 0);
        g_signal_connect(gesture, "released", G_CALLBACK(on_released), data);
        controller = GTK_EVENT_CONTROLLER(gesture);
    } else if (event == "scroll") {
        controller = gtk_event_controller_scroll_new(static_cast<GtkEventControllerScrollFlags>(
            GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES | GTK_EVENT_CONTROLLER_SCROLL_DISCRETE));
        g_signal_connect(controller, "scroll", G_CALLBACK(on_scroll), data);
    } else if (event == "hover") {
        controller = gtk_event_controller_motion_new();
        g_signal_connect(controller, "enter", G_CALLBACK(on_enter), data);
        g_signal_connect(controller, "leave", G_CALLBACK(on_leave), data);
    } else if (event == "hold") {
        // Watches presses in the capture phase, before the widget's own gestures can claim them.
        controller = gtk_event_controller_legacy_new();
        gtk_event_controller_set_propagation_phase(controller, GTK_PHASE_CAPTURE);
        g_signal_connect(controller, "event", G_CALLBACK(on_hold_event), data);
    } else {
        throw HostError::invalid(std::format("no event '{}'", event));
    }
    return controller_connection(widget, controller, std::move(slot));
}

} // namespace

std::unique_ptr<Connection> connect_event(GtkWidget* widget, std::string_view event,
                                          EventSink send) {
    if (event.starts_with("notify::")) {
        const auto [holder, spec, keep] = PropertyBinder::locate(
            G_OBJECT(widget), event.substr(std::string_view("notify::").size()));
        auto slot = slot_for(std::move(send));
        const auto signal = std::format("notify::{}", spec->name);
        const auto id = g_signal_connect(holder, signal.c_str(), G_CALLBACK(on_notify), slot.get());
        return signal_connection(holder, id, std::move(slot));
    }
    if (auto connection = connect_signal(widget, event, send)) {
        return connection;
    }
    return connect_controller(widget, event, std::move(send));
}

void emit_event(GtkWidget* widget, std::string_view event, const Value& value) {
    if (event == "clicked") {
        require_kind(widget, GTK_TYPE_BUTTON, "button", event);
        g_signal_emit_by_name(widget, "clicked");
    } else if (event == "toggle") {
        require_kind(widget, GTK_TYPE_SWITCH, "switch", event);
        auto* const toggle = GTK_SWITCH(widget);
        gtk_switch_set_active(toggle,
                              static_cast<gboolean>(gtk_switch_get_active(toggle) == FALSE));
    } else if (event == "change") {
        require_kind(widget, GTK_TYPE_RANGE, "scale", event);
        const auto number = value.as_f64();
        if (!number) {
            throw HostError::invalid(
                std::format("argument 3: expected a number, got {}", value.kind()));
        }
        gboolean handled = FALSE;
        g_signal_emit_by_name(widget, "change-value", GTK_SCROLL_JUMP, *number, &handled);
    } else if (event == "input") {
        const auto text = value.as_str();
        if (!text) {
            throw HostError::invalid(
                std::format("argument 3: expected a string, got {}", value.kind()));
        }
        require_kind(widget, GTK_TYPE_ENTRY, "entry", event);
        if (text->contains('\0')) {
            throw HostError::invalid("input: the text can't hold a NUL character");
        }
        gtk_editable_set_text(GTK_EDITABLE(widget), std::string(*text).c_str());
    } else if (event == "submit") {
        require_kind(widget, GTK_TYPE_ENTRY, "entry", event);
        g_signal_emit_by_name(widget, "activate");
    } else {
        throw HostError::invalid(std::format("can't emit '{}'", event));
    }
}

} // namespace lunebar::ui
