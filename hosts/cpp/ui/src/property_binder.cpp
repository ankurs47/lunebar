#include "lunebar/ui/property_binder.hpp"

#include "lunebar/contract/host_error.hpp"

#include "graph.hpp"

#include <gio/gio.h>
#include <gtk/gtk.h>

#include <algorithm>
#include <format>
#include <memory>
#include <ranges>
#include <span>

namespace lunebar::ui {

using contract::HostError;
using contract::Value;

namespace {

// Its own: `ui` comes after `platform` in the layers but does not depend on it, and this binder
// works on bare GObjects by name.
struct Unref {
    void operator()(void* object) const noexcept { g_object_unref(object); }
};
template <typename T> using Owned = std::unique_ptr<T, Unref>;

std::string with_dashes(std::string_view name) {
    std::string out(name);
    std::ranges::replace(out, '_', '-');
    return out;
}

// A GValue of `type`, unset on every way out, a throw included.
class ScopedValue {
public:
    explicit ScopedValue(GType type) { g_value_init(&value_, type); }
    ScopedValue(const ScopedValue&) = delete;
    ScopedValue& operator=(const ScopedValue&) = delete;
    ~ScopedValue() { g_value_unset(&value_); }
    GValue* get() { return &value_; }

private:
    GValue value_ = G_VALUE_INIT;
};

Owned<GObject> property_object(GObject* owner, GParamSpec* spec) {
    ScopedValue held(G_PARAM_SPEC_VALUE_TYPE(spec));
    g_object_get_property(owner, spec->name, held.get());
    // A reference of our own: the getter may hand out an object nothing else holds.
    return Owned<GObject>(G_OBJECT(g_value_dup_object(held.get())));
}

LocatedProperty locate_property(GObject* object, std::string_view name) {
    contract::reject_nul(name, "a property name");
    const auto* const type_name = G_OBJECT_TYPE_NAME(object);
    if (const auto dot = name.find('.'); dot != std::string_view::npos) {
        const auto holder_name = name.substr(0, dot);
        const auto [owner, spec, owner_keep] = locate_property(object, holder_name);
        // Reading a write-only property is a GLib critical.
        if ((spec->flags & G_PARAM_READABLE) == 0) {
            throw HostError::invalid(std::format("{}.{} isn't readable", type_name, holder_name));
        }
        const auto holds_object = g_type_is_a(G_PARAM_SPEC_VALUE_TYPE(spec), G_TYPE_OBJECT);
        auto inner = holds_object ? property_object(owner, spec) : Owned<GObject>();
        if (inner == nullptr) {
            throw HostError::invalid(std::format("{}.{} holds no object", type_name, holder_name));
        }
        auto found = locate_property(inner.get(), name.substr(dot + 1));
        if (found.keep == nullptr) {
            found.keep = std::move(inner);
        }
        return found;
    }
    auto* const spec =
        g_object_class_find_property(G_OBJECT_GET_CLASS(object), with_dashes(name).c_str());
    if (spec == nullptr) {
        throw HostError::invalid(std::format("{} has no property '{}'", type_name, name));
    }
    return {object, spec, nullptr};
}

std::string enum_choices(GEnumClass* klass) {
    std::string out = "one of ";
    for (const auto [i, value] : std::views::enumerate(std::span(klass->values, klass->n_values))) {
        out += std::format("{}'{}'", i == 0 ? "" : ", ", [&] {
            std::string nick = value.value_nick;
            std::ranges::replace(nick, '-', '_');
            return nick;
        }());
    }
    return out;
}

/// Sets `out` to the enum value named by `value`; the error is what was expected.
std::string to_enum(GType type, const Value& value, GValue* out) {
    const std::unique_ptr<GEnumClass, decltype(&g_type_class_unref)> klass(
        static_cast<GEnumClass*>(g_type_class_ref(type)), g_type_class_unref);
    const auto nick = value.as_str();
    auto* const entry = nick && !nick->contains('\0')
                            ? g_enum_get_value_by_nick(klass.get(), with_dashes(*nick).c_str())
                            : nullptr;
    if (entry == nullptr) {
        return enum_choices(klass.get());
    }
    g_value_set_enum(out, entry->value);
    return {};
}

template <typename T> std::optional<T> whole(const Value& value) {
    const auto n = value.as_i64();
    if (!n || *n < std::numeric_limits<T>::min() || *n > std::numeric_limits<T>::max()) {
        return std::nullopt;
    }
    return static_cast<T>(*n);
}

// The `fill_*` functions fill `out` (already initialised to the property's type) from `value`;
// each returns what was expected when it does not fit, else an empty string.

std::string_view fill_number(GValue* out, GType type, const Value& value) {
    if (type == G_TYPE_BOOLEAN) {
        const auto flag = value.as_bool();
        if (!flag) {
            return "true or false";
        }
        g_value_set_boolean(out, static_cast<gboolean>(*flag));
    } else if (type == G_TYPE_INT) {
        const auto n = whole<gint>(value);
        if (!n) {
            return "a whole number";
        }
        g_value_set_int(out, *n);
    } else if (type == G_TYPE_UINT) {
        const auto n = whole<guint>(value);
        if (!n) {
            return "a whole number";
        }
        g_value_set_uint(out, *n);
    } else {
        const auto n = value.as_f64();
        if (!n) {
            return "a number";
        }
        type == G_TYPE_FLOAT ? g_value_set_float(out, static_cast<gfloat>(*n))
                             : g_value_set_double(out, *n);
    }
    return {};
}

std::string_view fill_string(GValue* out, const Value& value) {
    if (!value.is_null() && !value.as_str()) {
        return "a string";
    }
    const auto text = value.as_str();
    if (text && text->contains('\0')) {
        return "a string without NUL characters";
    }
    g_value_set_string(out, text ? std::string(*text).c_str() : nullptr);
    return {};
}

std::string_view fill_file(GValue* out, const Value& value) {
    if (value.is_null()) {
        g_value_set_object(out, nullptr);
        return {};
    }
    const auto path = value.as_str();
    if (!path || path->contains('\0')) {
        return "a path or URI";
    }
    const std::string text(*path);
    // A path or any URI (`file:/tmp/a.png` has no `//`).
    const Owned<GFile> file(g_file_new_for_commandline_arg(text.c_str()));
    g_value_set_object(out, file.get());
    return {};
}

// A graph's values: a list of numbers.
std::string_view fill_samples(GValue* out, const Value& value) {
    const auto* const items = value.as_array();
    if (items == nullptr) {
        return "a list of numbers";
    }
    Samples samples;
    for (const auto& item : *items) {
        const auto number = item.as_f64();
        if (!number) {
            return "a list of numbers";
        }
        samples.values.push_back(*number);
    }
    g_value_set_boxed(out, &samples);
    return {};
}

std::string fill_widget(GValue* out, GType type, const Value& value,
                        const PropertyBinder::WidgetLookup& lookup) {
    if (value.is_null()) {
        g_value_set_object(out, nullptr);
        return {};
    }
    const auto id = value.as_u32();
    if (!id) {
        return "a widget";
    }
    GtkWidget* const widget = lookup(*id).gobj();
    // A handle of another kind of widget is not a value of this property's type.
    if (g_type_is_a(G_OBJECT_TYPE(widget), type) != FALSE) {
        g_value_set_object(out, widget);
        return {};
    }
    return std::format("a {}", g_type_name(type));
}

std::string fill(GValue* out, GType type, const Value& value,
                 const PropertyBinder::WidgetLookup& lookup) {
    if (type == G_TYPE_BOOLEAN || type == G_TYPE_INT || type == G_TYPE_UINT ||
        type == G_TYPE_FLOAT || type == G_TYPE_DOUBLE) {
        return std::string(fill_number(out, type, value));
    }
    if (type == G_TYPE_STRING) {
        return std::string(fill_string(out, value));
    }
    if (g_type_is_a(type, G_TYPE_ENUM)) {
        return to_enum(type, value, out);
    }
    if (g_type_is_a(type, G_TYPE_FILE)) {
        return std::string(fill_file(out, value));
    }
    if (g_type_is_a(type, GTK_TYPE_WIDGET)) {
        return fill_widget(out, type, value, lookup);
    }
    if (type == samples_type()) {
        return std::string(fill_samples(out, value));
    }
    return std::format("a value of a type the bridge doesn't convert ({})", g_type_name(type));
}

// GTK crashes showing a popover whose anchor is not in a shown window.
void check_popover_shown(GObject* object, std::string_view name, const Value& value) {
    if (!GTK_IS_POPOVER(object) || name != "visible" || value.as_bool() != true) {
        return;
    }
    auto* const parent = gtk_widget_get_parent(GTK_WIDGET(object));
    if (parent == nullptr || (gtk_widget_get_mapped(parent) == 0)) {
        throw HostError::invalid("a popover shows only on a shown widget");
    }
}

// A double that rounds into a float property's range is still out of it.
bool beyond_float_range(GParamSpec* spec, const Value& value) {
    if (!G_IS_PARAM_SPEC_FLOAT(spec)) {
        return false;
    }
    const auto n = value.as_f64();
    const auto* limits = G_PARAM_SPEC_FLOAT(spec);
    return n &&
           (*n < static_cast<double>(limits->minimum) || *n > static_cast<double>(limits->maximum));
}

} // namespace

LocatedProperty PropertyBinder::locate(GObject* object, std::string_view name) {
    return locate_property(object, name);
}

void PropertyBinder::set(GObject* object, std::string_view name, const Value& value) const {
    const auto [holder, spec, keep] = locate_property(object, name);
    const auto* const type_name = G_OBJECT_TYPE_NAME(holder);
    check_popover_shown(holder, spec->name, value);
    if ((spec->flags & G_PARAM_WRITABLE) == 0 || (spec->flags & G_PARAM_CONSTRUCT_ONLY) != 0) {
        throw HostError::invalid(std::format("{}.{} can't be set", type_name, name));
    }
    if (beyond_float_range(spec, value)) {
        throw HostError::invalid(std::format("{}.{}: out of range", type_name, name));
    }
    ScopedValue converted(G_PARAM_SPEC_VALUE_TYPE(spec));
    const auto expected = fill(converted.get(), G_PARAM_SPEC_VALUE_TYPE(spec), value, lookup_);
    // GLib calls a null object "invalid", so only the numbers and enums are range-checked.
    const bool is_object = g_type_is_a(G_PARAM_SPEC_VALUE_TYPE(spec), G_TYPE_OBJECT) != FALSE;
    const bool valid =
        expected.empty() && (is_object || g_param_value_is_valid(spec, converted.get()) != FALSE);
    if (valid) {
        g_object_set_property(holder, spec->name, converted.get());
    }
    if (!expected.empty()) {
        throw HostError::invalid(
            std::format("{}.{}: expected {}, got {}", type_name, name, expected, value.kind()));
    }
    if (!valid) {
        throw HostError::invalid(std::format("{}.{}: out of range", type_name, name));
    }
}

namespace {

Value read_enum(GType type, const GValue* held) {
    const std::unique_ptr<GEnumClass, decltype(&g_type_class_unref)> klass(
        static_cast<GEnumClass*>(g_type_class_ref(type)), g_type_class_unref);
    auto* const entry = g_enum_get_value(klass.get(), g_value_get_enum(held));
    if (entry == nullptr) {
        return {};
    }
    std::string nick = entry->value_nick;
    std::ranges::replace(nick, '-', '_');
    return {std::move(nick)};
}

Value read_file(const GValue* held) {
    auto* const file = G_FILE(g_value_get_object(held));
    if (file == nullptr) {
        return {};
    }
    const std::unique_ptr<char, decltype(&g_free)> uri(g_file_get_uri(file), g_free);
    return {std::string(uri.get())};
}

Value read_scalar(GType type, const GValue* held) {
    if (type == G_TYPE_BOOLEAN) {
        return {static_cast<bool>(g_value_get_boolean(held))};
    }
    if (type == G_TYPE_INT) {
        return {static_cast<std::int64_t>(g_value_get_int(held))};
    }
    if (type == G_TYPE_UINT) {
        return {static_cast<std::int64_t>(g_value_get_uint(held))};
    }
    if (type == G_TYPE_FLOAT) {
        return {static_cast<double>(g_value_get_float(held))};
    }
    return {g_value_get_double(held)};
}

Value read_samples(const GValue* held) {
    const auto* const samples = static_cast<const Samples*>(g_value_get_boxed(held));
    contract::ValueArray numbers;
    if (samples != nullptr) {
        std::ranges::transform(samples->values, std::back_inserter(numbers),
                               [](double number) { return Value(number); });
    }
    return Value::array(std::move(numbers));
}

Value read_value(GType type, const GValue* held, std::string_view name) {
    if (type == G_TYPE_STRING) {
        const auto* const text = g_value_get_string(held);
        return text == nullptr ? Value() : Value(std::string(text));
    }
    if (g_type_is_a(type, G_TYPE_ENUM)) {
        return read_enum(type, held);
    }
    if (g_type_is_a(type, G_TYPE_FILE)) {
        return read_file(held);
    }
    if (type == samples_type()) {
        return read_samples(held);
    }
    const bool scalar = type == G_TYPE_BOOLEAN || type == G_TYPE_INT || type == G_TYPE_UINT ||
                        type == G_TYPE_FLOAT || type == G_TYPE_DOUBLE;
    if (!scalar) {
        throw HostError::invalid(std::format("can't read {} ({})", name, g_type_name(type)));
    }
    return read_scalar(type, held);
}

} // namespace

Value PropertyBinder::get(GObject* object, std::string_view name) const {
    const auto [holder, spec, keep] = locate_property(object, name);
    if ((spec->flags & G_PARAM_READABLE) == 0) {
        throw HostError::invalid(
            std::format("{}.{} can't be read", G_OBJECT_TYPE_NAME(holder), name));
    }
    const auto type = G_PARAM_SPEC_VALUE_TYPE(spec);
    ScopedValue held(type);
    g_object_get_property(holder, spec->name, held.get());
    return read_value(type, held.get(), name);
}

} // namespace lunebar::ui
