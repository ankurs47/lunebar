#include "lunebar/ui/property_binder.hpp"

#include "lunebar/contract/host_error.hpp"

#include <gio/gio.h>
#include <gtk/gtk.h>

#include <algorithm>
#include <format>
#include <memory>
#include <ranges>

namespace lunebar::ui {

using contract::HostError;
using contract::Value;

namespace {

struct Unref {
    void operator()(void* object) const noexcept { g_object_unref(object); }
};
template <typename T> using Owned = std::unique_ptr<T, Unref>;

/// The object that holds a property and the property's spec.
struct Located {
    GObject* holder;
    GParamSpec* spec;
};

std::string with_dashes(std::string_view name) {
    std::string out(name);
    std::ranges::replace(out, '_', '-');
    return out;
}

Located locate(GObject* object, std::string_view name) {
    const auto type_name = G_OBJECT_TYPE_NAME(object);
    if (const auto dot = name.find('.'); dot != std::string_view::npos) {
        const auto holder_name = name.substr(0, dot);
        const auto [owner, spec] = locate(object, holder_name);
        // Reading a write-only property is a GLib critical.
        if ((spec->flags & G_PARAM_READABLE) == 0) {
            throw HostError::invalid(std::format("{}.{} isn't readable", type_name, holder_name));
        }
        const auto holds_object = g_type_is_a(G_PARAM_SPEC_VALUE_TYPE(spec), G_TYPE_OBJECT);
        GObject* inner = nullptr;
        if (holds_object) {
            GValue held = G_VALUE_INIT;
            g_value_init(&held, G_PARAM_SPEC_VALUE_TYPE(spec));
            g_object_get_property(owner, spec->name, &held);
            inner = G_OBJECT(g_value_get_object(&held));
            g_value_unset(&held);
        }
        if (inner == nullptr) {
            throw HostError::invalid(std::format("{}.{} holds no object", type_name, holder_name));
        }
        // `inner` is kept alive by the property that holds it, which this call does not change.
        return locate(inner, name.substr(dot + 1));
    }
    const auto spec =
        g_object_class_find_property(G_OBJECT_GET_CLASS(object), with_dashes(name).c_str());
    if (spec == nullptr) {
        throw HostError::invalid(std::format("{} has no property '{}'", type_name, name));
    }
    return {object, spec};
}

std::string enum_choices(GEnumClass* klass) {
    std::string out = "one of ";
    for (guint i = 0; i < klass->n_values; ++i) {
        out += std::format("{}'{}'", i == 0 ? "" : ", ", [&] {
            std::string nick = klass->values[i].value_nick;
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
    const auto entry =
        nick ? g_enum_get_value_by_nick(klass.get(), with_dashes(*nick).c_str()) : nullptr;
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

/// Fills `out` (already initialised to the property's type) from `value`; returns what was
/// expected when it does not fit, else an empty string.
std::string fill(GValue* out, GType type, const Value& value,
                 const PropertyBinder::WidgetLookup& lookup) {
    if (type == G_TYPE_BOOLEAN) {
        const auto flag = value.as_bool();
        if (!flag) {
            return "true or false";
        }
        g_value_set_boolean(out, *flag);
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
    } else if (type == G_TYPE_FLOAT || type == G_TYPE_DOUBLE) {
        const auto n = value.as_f64();
        if (!n) {
            return "a number";
        }
        type == G_TYPE_FLOAT ? g_value_set_float(out, static_cast<gfloat>(*n))
                             : g_value_set_double(out, *n);
    } else if (type == G_TYPE_STRING) {
        if (!value.is_null() && !value.as_str()) {
            return "a string";
        }
        const auto text = value.as_str();
        g_value_set_string(out, text ? std::string(*text).c_str() : nullptr);
    } else if (g_type_is_a(type, G_TYPE_ENUM)) {
        return to_enum(type, value, out);
    } else if (g_type_is_a(type, G_TYPE_FILE)) {
        const auto path = value.as_str();
        if (!path) {
            return "a path or URI";
        }
        const std::string text(*path);
        const Owned<GFile> file(text.contains("://") ? g_file_new_for_uri(text.c_str())
                                                     : g_file_new_for_path(text.c_str()));
        g_value_set_object(out, file.get());
    } else if (g_type_is_a(type, GTK_TYPE_WIDGET)) {
        if (value.is_null()) {
            g_value_set_object(out, nullptr);
            return {};
        }
        const auto id = value.as_u32();
        if (!id) {
            return "a widget";
        }
        g_value_set_object(out, lookup(*id));
    } else {
        return std::format("a value of a type the bridge doesn't convert ({})", g_type_name(type));
    }
    return {};
}

// GTK crashes showing a popover whose anchor is not in a shown window.
void check_popover_shown(GObject* object, std::string_view name, const Value& value) {
    if (!GTK_IS_POPOVER(object) || name != "visible" || value.as_bool() != true) {
        return;
    }
    const auto parent = gtk_widget_get_parent(GTK_WIDGET(object));
    if (parent == nullptr || !gtk_widget_get_mapped(parent)) {
        throw HostError::invalid("a popover shows only on a shown widget");
    }
}

} // namespace

void PropertyBinder::set(GObject* object, std::string_view name, const Value& value) const {
    const auto [holder, spec] = locate(object, name);
    const auto type_name = G_OBJECT_TYPE_NAME(holder);
    check_popover_shown(holder, spec->name, value);
    if ((spec->flags & G_PARAM_WRITABLE) == 0 || (spec->flags & G_PARAM_CONSTRUCT_ONLY) != 0) {
        throw HostError::invalid(std::format("{}.{} can't be set", type_name, name));
    }
    GValue converted = G_VALUE_INIT;
    g_value_init(&converted, G_PARAM_SPEC_VALUE_TYPE(spec));
    const auto expected = fill(&converted, G_PARAM_SPEC_VALUE_TYPE(spec), value, lookup_);
    // GLib calls a null object "invalid", so only the numbers and enums are range-checked.
    const auto checked = !g_type_is_a(G_PARAM_SPEC_VALUE_TYPE(spec), G_TYPE_OBJECT);
    const auto valid = expected.empty() && (!checked || g_param_value_is_valid(spec, &converted));
    if (valid) {
        g_object_set_property(holder, spec->name, &converted);
    }
    g_value_unset(&converted);
    if (!expected.empty()) {
        throw HostError::invalid(
            std::format("{}.{}: expected {}, got {}", type_name, name, expected, value.kind()));
    }
    if (!valid) {
        throw HostError::invalid(std::format("{}.{}: out of range", type_name, name));
    }
}

Value PropertyBinder::get(GObject* object, std::string_view name) const {
    const auto [holder, spec] = locate(object, name);
    if ((spec->flags & G_PARAM_READABLE) == 0) {
        throw HostError::invalid(
            std::format("{}.{} can't be read", G_OBJECT_TYPE_NAME(holder), name));
    }
    const auto type = G_PARAM_SPEC_VALUE_TYPE(spec);
    GValue held = G_VALUE_INIT;
    g_value_init(&held, type);
    g_object_get_property(holder, spec->name, &held);
    Value result;
    if (type == G_TYPE_BOOLEAN) {
        result = Value(static_cast<bool>(g_value_get_boolean(&held)));
    } else if (type == G_TYPE_INT) {
        result = Value(static_cast<std::int64_t>(g_value_get_int(&held)));
    } else if (type == G_TYPE_UINT) {
        result = Value(static_cast<std::int64_t>(g_value_get_uint(&held)));
    } else if (type == G_TYPE_FLOAT) {
        result = Value(static_cast<double>(g_value_get_float(&held)));
    } else if (type == G_TYPE_DOUBLE) {
        result = Value(g_value_get_double(&held));
    } else if (type == G_TYPE_STRING) {
        if (const auto text = g_value_get_string(&held)) {
            result = Value(std::string(text));
        }
    } else if (g_type_is_a(type, G_TYPE_ENUM)) {
        const std::unique_ptr<GEnumClass, decltype(&g_type_class_unref)> klass(
            static_cast<GEnumClass*>(g_type_class_ref(type)), g_type_class_unref);
        if (const auto entry = g_enum_get_value(klass.get(), g_value_get_enum(&held))) {
            std::string nick = entry->value_nick;
            std::ranges::replace(nick, '-', '_');
            result = Value(std::move(nick));
        }
    } else if (g_type_is_a(type, G_TYPE_FILE)) {
        if (const auto file = G_FILE(g_value_get_object(&held))) {
            const std::unique_ptr<char, decltype(&g_free)> uri(g_file_get_uri(file), g_free);
            result = Value(std::string(uri.get()));
        }
    } else {
        g_value_unset(&held);
        throw HostError::invalid(std::format("can't read {} ({})", name, g_type_name(type)));
    }
    g_value_unset(&held);
    return result;
}

} // namespace lunebar::ui
