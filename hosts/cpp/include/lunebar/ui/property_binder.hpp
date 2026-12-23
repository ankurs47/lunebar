#pragma once

#include "lunebar/contract/value.hpp"

#include <glib-object.h>
#include <gtkmm/widget.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>

namespace lunebar::ui {

/// A property and the object that holds it. `keep` owns the holder when it was reached through a
/// property, whose getter may have made it just now; hold the result while using `holder`.
struct LocatedProperty {
    GObject* holder;
    GParamSpec* spec;
    std::shared_ptr<GObject> keep;
};

/// Reads and writes GObject properties by name as plain values, for the JS layer's widget props:
/// enums go by nick (`-` written `_`), every value is checked against the property's type and
/// range, and a dotted name reaches into an object property (`adjustment.value` on a scale). A
/// value that does not fit is a `HostError::invalid`, never a GLib critical.
class PropertyBinder {
public:
    /// The widget JS holds under `id`; throws `HostError::invalid` when there is none.
    using WidgetLookup = std::move_only_function<Gtk::Widget&(std::uint32_t id) const>;

    explicit PropertyBinder(WidgetLookup lookup) : lookup_(std::move(lookup)) {}

    /// Where the property `name` lives; a dotted name reaches into object properties. Throws
    /// `HostError::invalid` for one that is missing or cannot be read through.
    [[nodiscard]] static LocatedProperty locate(GObject* object, std::string_view name);

    void set(GObject* object, std::string_view name, const contract::Value& value) const;
    [[nodiscard]] contract::Value get(GObject* object, std::string_view name) const;

private:
    WidgetLookup lookup_;
};

} // namespace lunebar::ui
