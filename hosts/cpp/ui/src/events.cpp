#include "lunebar/ui/events.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/ui/property_binder.hpp"
#include "lunebar/ui/widgets.hpp"

#include <gtkmm/adjustment.h>
#include <gtkmm/button.h>
#include <gtkmm/entry.h>
#include <gtkmm/eventcontrollerlegacy.h>
#include <gtkmm/eventcontrollermotion.h>
#include <gtkmm/eventcontrollerscroll.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/range.h>
#include <gtkmm/switch.h>
#include <sigc++/scoped_connection.h>

#include <algorithm>
#include <format>
#include <memory>

namespace lunebar::ui {

using contract::HostError;
using contract::Value;

namespace {

/// What a signal handler is handed: the sink, which lives as long as the connection.
struct Slot : std::enable_shared_from_this<Slot> {
    explicit Slot(EventSink sink) : send(std::move(sink)) {}

    EventSink send;

    // GTK calls this from C: nothing may unwind into it.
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

/// The widget as its gtkmm type, or a `HostError` that names what the event needs.
template <typename T>
T& require_kind(GtkWidget* widget, std::string_view what, std::string_view event) {
    if (auto* const typed = dynamic_cast<T*>(&wrapped(widget))) {
        return *typed;
    }
    throw HostError::invalid(std::format("{}: not a {}", event, what));
}

/// A reference to the GObject itself, not to its gtkmm wrapper: a wrapper that its owner deletes
/// (an unmanaged one) must not leave this reference to unreference through a dangling pointer.
/// The handlers read the widget through the wrapper `Glib::wrap` made, which lives as long as the
/// object does, and go with it.
std::shared_ptr<GObject> hold(gpointer object) {
    return {static_cast<GObject*>(g_object_ref(object)), g_object_unref};
}

/// A signal's connection: dropping it disconnects first, so the slot is never called after it goes.
std::unique_ptr<Connection> signal_connection(std::shared_ptr<GObject> held,
                                              const sigc::connection& connection,
                                              std::shared_ptr<Slot> slot) {
    return std::make_unique<Connection>(
        [held = std::move(held), connection = sigc::scoped_connection(connection),
         slot = std::move(slot)]() mutable { connection.disconnect(); });
}

std::shared_ptr<Slot> slot_for(EventSink send) {
    return std::make_shared<Slot>(std::move(send));
}

/// The widget's own signals that an event is; null for the rest.
std::unique_ptr<Connection> connect_signal(GtkWidget* widget, std::string_view event,
                                           EventSink& send) {
    const auto connect = [&](Gtk::Widget& target, auto&& attach) {
        auto slot = slot_for(std::move(send));
        auto connection = attach(slot.get());
        return signal_connection(hold(target.gobj()), connection, std::move(slot));
    };
    if (event == "clicked") {
        auto& button = require_kind<Gtk::Button>(widget, "button", event);
        return connect(button, [&button](Slot* slot) {
            // Before the widget's own handlers, as GTK's `g_signal_connect` would run them.
            return button.signal_clicked().connect([slot] { slot->report(Value()); }, false);
        });
    }
    if (event == "change") {
        auto& range = require_kind<Gtk::Range>(widget, "scale", event);
        return connect(range, [&range](Slot* slot) {
            return range.signal_change_value().connect(
                [slot, &range](Gtk::ScrollType /*scroll*/, double value) {
                    const auto adjustment = range.get_adjustment();
                    const auto lower = adjustment->get_lower();
                    const auto top =
                        std::max(lower, adjustment->get_upper() - adjustment->get_page_size());
                    slot->report(Value(std::clamp(value, lower, top)));
                    return false;
                },
                false);
        });
    }
    if (event == "toggle") {
        auto& toggle = require_kind<Gtk::Switch>(widget, "switch", event);
        return connect(toggle, [&toggle](Slot* slot) {
            // Setting `state` then `active` from JS asks for the state it already has: not a
            // toggle.
            return toggle.signal_state_set().connect(
                [slot, &toggle](bool state) {
                    if (state != toggle.get_state()) {
                        slot->report(Value(state));
                    }
                    return true;
                },
                false);
        });
    }
    if (event == "input") {
        auto& entry = require_kind<Gtk::Entry>(widget, "entry", event);
        return connect(entry, [&entry](Slot* slot) {
            return entry.signal_changed().connect(
                [slot, &entry] { slot->report(Value(std::string(entry.get_text()))); }, false);
        });
    }
    if (event == "submit") {
        auto& entry = require_kind<Gtk::Entry>(widget, "entry", event);
        return connect(entry, [&entry](Slot* slot) {
            return entry.signal_activate().connect(
                [slot, &entry] { slot->report(Value(std::string(entry.get_text()))); }, false);
        });
    }
    return nullptr;
}

/// A controller on a widget, for as long as the connection lives. The widget owns its controller,
/// and disposing the widget (a window destroyed before this connection is freed) drops it: a
/// reference of our own to each keeps the pointers valid to check.
std::unique_ptr<Connection>
controller_connection(Gtk::Widget& widget, const Glib::RefPtr<Gtk::EventController>& controller,
                      std::vector<sigc::connection> connections, std::shared_ptr<Slot> slot) {
    widget.add_controller(controller);
    return std::make_unique<Connection>([held = hold(widget.gobj()), controller,
                                         connections = std::move(connections),
                                         slot = std::move(slot)]() mutable {
        // The handlers hold the slot as raw data and it goes with this connection, while the
        // controller may live on (another reference, or a signal still being delivered).
        for (auto& connection : connections) {
            connection.disconnect();
        }
        if (gtk_event_controller_get_widget(controller->gobj()) == GTK_WIDGET(held.get())) {
            // The C call: no wrapper is made for a widget that is going away.
            gtk_widget_remove_controller(GTK_WIDGET(held.get()),
                                         GTK_EVENT_CONTROLLER(controller->gobj()));
        }
    });
}

bool is_press(Gdk::Event::Type type) {
    return type == Gdk::Event::Type::BUTTON_PRESS || type == Gdk::Event::Type::TOUCH_BEGIN;
}

// A drag cut short (a popover closing, another grab) ends the hold too.
bool is_release(Gdk::Event::Type type) {
    return type == Gdk::Event::Type::BUTTON_RELEASE || type == Gdk::Event::Type::TOUCH_END ||
           type == Gdk::Event::Type::TOUCH_CANCEL || type == Gdk::Event::Type::GRAB_BROKEN;
}

std::unique_ptr<Connection> connect_controller(GtkWidget* widget, std::string_view event,
                                               EventSink send) {
    auto& target = require_kind<Gtk::Widget>(widget, "widget", event);
    auto slot = slot_for(std::move(send));
    auto* const data = slot.get();
    const auto finish = [&](const Glib::RefPtr<Gtk::EventController>& controller,
                            std::vector<sigc::connection> connections) {
        return controller_connection(target, controller, std::move(connections), std::move(slot));
    };
    if (event == "click") {
        const auto gesture = Gtk::GestureClick::create();
        gesture->set_button(0);
        return finish(
            gesture, {gesture->signal_released().connect([data, gesture = gesture.get()](
                                                             int /*presses*/, double x, double y) {
                const auto* const where = gesture->get_widget();
                if (where != nullptr && where->contains(x, y)) {
                    data->report(Value(static_cast<std::int64_t>(gesture->get_current_button())));
                }
            })});
    }
    if (event == "scroll") {
        const auto scroll = Gtk::EventControllerScroll::create();
        scroll->set_flags(Gtk::EventControllerScroll::Flags::BOTH_AXES |
                          Gtk::EventControllerScroll::Flags::DISCRETE);
        return finish(scroll, {scroll->signal_scroll().connect(
                                  [data](double dx, double dy) {
                                      data->report(Value::object({{"dx", dx}, {"dy", dy}}));
                                      return true;
                                  },
                                  false)});
    }
    if (event == "hover") {
        const auto motion = Gtk::EventControllerMotion::create();
        return finish(motion,
                      {motion->signal_enter().connect(
                           [data](double /*x*/, double /*y*/) { data->report(Value(true)); }),
                       motion->signal_leave().connect([data] { data->report(Value(false)); })});
    }
    if (event == "hold") {
        // Watches presses in the capture phase, before the widget's own gestures can claim them.
        const auto legacy = Gtk::EventControllerLegacy::create();
        legacy->set_propagation_phase(Gtk::PropagationPhase::CAPTURE);
        return finish(legacy, {legacy->signal_event().connect(
                                  [data](const Glib::RefPtr<const Gdk::Event>& occurred) {
                                      const auto type = occurred->get_event_type();
                                      if (is_press(type)) {
                                          data->report(Value(true));
                                      } else if (is_release(type)) {
                                          data->report(Value(false));
                                      }
                                      return false;
                                  },
                                  false)});
    }
    throw HostError::invalid(std::format("no event '{}'", event));
}

} // namespace

std::unique_ptr<Connection> connect_event(GtkWidget* widget, std::string_view event,
                                          EventSink send) {
    if (event.starts_with("notify::")) {
        const auto [holder, spec, keep] = PropertyBinder::locate(
            G_OBJECT(widget), event.substr(std::string_view("notify::").size()));
        // `wrap_auto` also covers an object whose wrapper is an interface; we hold our own ref.
        auto held = hold(holder);
        auto* const object = Glib::wrap_auto(held.get(), false);
        if (object == nullptr) {
            throw HostError::invalid(std::format("{}: can't watch that property", event));
        }
        auto slot = slot_for(std::move(send));
        auto* const data = slot.get();
        auto connection =
            object->connect_property_changed(spec->name, [data] { data->report(Value()); });
        return signal_connection(std::move(held), connection, std::move(slot));
    }
    if (auto connection = connect_signal(widget, event, send)) {
        return connection;
    }
    return connect_controller(widget, event, std::move(send));
}

void emit_event(GtkWidget* widget, std::string_view event, const Value& value) {
    if (event == "clicked") {
        // gtkmm's signal proxies connect but do not emit.
        require_kind<Gtk::Button>(widget, "button", event);
        g_signal_emit_by_name(widget, "clicked");
    } else if (event == "toggle") {
        auto& toggle = require_kind<Gtk::Switch>(widget, "switch", event);
        toggle.set_active(!toggle.get_active());
    } else if (event == "change") {
        auto& range = require_kind<Gtk::Range>(widget, "scale", event);
        const auto number = value.as_f64();
        if (!number) {
            throw HostError::invalid(
                std::format("argument 3: expected a number, got {}", value.kind()));
        }
        gboolean handled = FALSE;
        g_signal_emit_by_name(range.gobj(), "change-value", GTK_SCROLL_JUMP, *number, &handled);
    } else if (event == "input") {
        const auto text = value.as_str();
        if (!text) {
            throw HostError::invalid(
                std::format("argument 3: expected a string, got {}", value.kind()));
        }
        auto& entry = require_kind<Gtk::Entry>(widget, "entry", event);
        if (text->contains('\0')) {
            throw HostError::invalid("input: the text can't hold a NUL character");
        }
        entry.set_text(std::string(*text));
    } else if (event == "submit") {
        require_kind<Gtk::Entry>(widget, "entry", event);
        g_signal_emit_by_name(widget, "activate");
    } else {
        throw HostError::invalid(std::format("can't emit '{}'", event));
    }
}

} // namespace lunebar::ui
