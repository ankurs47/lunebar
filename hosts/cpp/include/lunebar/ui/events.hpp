#pragma once

#include "lunebar/contract/value.hpp"

#include <gtkmm/widget.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string_view>

namespace lunebar::ui {

/// A widget event's connection: destroying it disconnects, so nothing it captured is called after.
class Connection {
public:
    explicit Connection(std::move_only_function<void()> disconnect) noexcept
        : disconnect_(std::move(disconnect)) {}
    ~Connection() {
        if (disconnect_) {
            disconnect_();
        }
    }

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    Connection(Connection&&) = delete;
    Connection& operator=(Connection&&) = delete;

private:
    std::move_only_function<void()> disconnect_;
};

/// What an event reports with: its value, or null for one that carries none.
using EventSink = std::move_only_function<void(contract::Value)>;

/// Calls `send` when `widget` has the event `event`:
///  - `clicked`: a button's primary click, which keyboard activation also emits;
///  - `click`: a mouse button released inside the widget, with the button number;
///  - `scroll`: a discrete scroll step, as `{ dx, dy }`;
///  - `hover`: `true` as the pointer enters, `false` as it leaves;
///  - `hold`: `true` as a button or touch goes down on the widget, `false` as it comes up;
///  - `change`: a scale moved by the user, with its new value;
///  - `toggle`: a switch flipped by the user, with the state asked for (not applied: JS follows);
///  - `input`: an entry's text changed, with the text;
///  - `submit`: Enter in an entry, with its text;
///  - `notify::<prop>`: the property changed (dotted names reach into object properties).
/// Throws `HostError::invalid` for an unknown event or a widget of the wrong kind.
[[nodiscard]] std::unique_ptr<Connection> connect_event(Gtk::Widget& widget, std::string_view event,
                                                        EventSink send);

/// Does what a user would do, for tests: `clicked` on a button, `toggle` on a switch, `change` to
/// `value` on a scale, `input` of the text `value` in an entry, `submit` (Enter) in an entry.
void emit_event(Gtk::Widget& widget, std::string_view event, const contract::Value& value);

/// The few widget methods that are not properties, by GTK's names: a grid's `attach(child, column,
/// row, width)`, a level bar's `add_offset_value(name, value)` and `remove_offset_value(name)`, a
/// stack's `add_named(child, name)`. `child_of` finds the widget a handle names.
using WidgetOf = std::move_only_function<Gtk::Widget&(std::uint32_t) const>;
void invoke_method(Gtk::Widget& widget, std::string_view method,
                   std::span<const contract::Value> values, const WidgetOf& child_of);

} // namespace lunebar::ui
