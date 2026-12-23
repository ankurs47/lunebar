#include "lunebar/platform/dbus/variant.hpp"

#include <cmath>
#include <format>
#include <limits>

namespace lunebar::platform::dbus {

namespace {

using Result = std::expected<OwnedVariant, std::string>;

OwnedVariant own(GVariant* floating) {
    return OwnedVariant(g_variant_ref_sink(floating));
}

OwnedVariant child(GVariant* parent, gsize index) {
    return OwnedVariant(g_variant_get_child_value(parent, index));
}

std::string type_name(const GVariantType* type) {
    const auto* const text = g_variant_type_peek_string(type);
    return {text, g_variant_type_get_string_length(type)};
}

std::string text_of(GVariant* value) {
    return g_variant_get_string(value, nullptr);
}

Json integer(GVariant* value) {
    switch (g_variant_classify(value)) {
    case G_VARIANT_CLASS_BYTE:
        return g_variant_get_byte(value);
    case G_VARIANT_CLASS_INT16:
        return g_variant_get_int16(value);
    case G_VARIANT_CLASS_UINT16:
        return g_variant_get_uint16(value);
    case G_VARIANT_CLASS_INT32:
        return g_variant_get_int32(value);
    case G_VARIANT_CLASS_UINT32:
        return g_variant_get_uint32(value);
    case G_VARIANT_CLASS_INT64:
        return g_variant_get_int64(value);
    case G_VARIANT_CLASS_UINT64:
        return g_variant_get_uint64(value);
    case G_VARIANT_CLASS_DOUBLE: {
        const double number = g_variant_get_double(value);
        return std::isfinite(number) ? Json(number) : Json(nullptr);
    }
    default:
        return nullptr;
    }
}

Json dictionary(GVariant* value) {
    auto entries = Json::object();
    const gsize count = g_variant_n_children(value);
    for (gsize i = 0; i < count; ++i) {
        const auto entry = child(value, i);
        const auto key = child(entry.get(), 0);
        const bool is_text = g_variant_is_of_type(key.get(), G_VARIANT_TYPE_STRING) != 0 ||
                             g_variant_is_of_type(key.get(), G_VARIANT_TYPE_OBJECT_PATH) != 0 ||
                             g_variant_is_of_type(key.get(), G_VARIANT_TYPE_SIGNATURE) != 0;
        const auto name = is_text ? text_of(key.get()) : to_json(key.get()).dump();
        entries[name] = to_json(child(entry.get(), 1).get());
    }
    return entries;
}

Json list(GVariant* value) {
    auto items = Json::array();
    const gsize count = g_variant_n_children(value);
    for (gsize i = 0; i < count; ++i) {
        items.push_back(to_json(child(value, i).get()));
    }
    return items;
}

// JS can hand over a string that is not UTF-8 (a lone surrogate), which `dump` would throw on.
std::string shown(const Json& value) {
    return value.dump(-1, ' ', false, Json::error_handler_t::replace);
}

Result wrong(const Json& value, const GVariantType* type) {
    return std::unexpected(
        std::format("{} doesn't fit D-Bus type {}", shown(value), type_name(type)));
}

template <typename Narrow> std::optional<Narrow> fits(const Json& value) {
    if (!value.is_number_integer()) {
        return std::nullopt;
    }
    if constexpr (std::is_unsigned_v<Narrow>) {
        if (value.is_number_integer() && !value.is_number_unsigned() &&
            value.get<std::int64_t>() < 0) {
            return std::nullopt;
        }
        const auto number = value.get<std::uint64_t>();
        return number <= std::numeric_limits<Narrow>::max()
                   ? std::optional<Narrow>(static_cast<Narrow>(number))
                   : std::nullopt;
    } else {
        if (value.is_number_unsigned() &&
            value.get<std::uint64_t>() >
                static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
            return std::nullopt;
        }
        const auto number = value.get<std::int64_t>();
        return number >= std::numeric_limits<Narrow>::min() &&
                       number <= std::numeric_limits<Narrow>::max()
                   ? std::optional<Narrow>(static_cast<Narrow>(number))
                   : std::nullopt;
    }
}

Result integer_of(const Json& value, const GVariantType* type, char code) {
    const auto made = [&](auto number, auto make) -> Result {
        if (!number) {
            return wrong(value, type);
        }
        return own(make(*number));
    };
    switch (code) {
    case 'y':
        return made(fits<std::uint8_t>(value), g_variant_new_byte);
    case 'n':
        return made(fits<std::int16_t>(value), g_variant_new_int16);
    case 'q':
        return made(fits<std::uint16_t>(value), g_variant_new_uint16);
    case 'i':
        return made(fits<std::int32_t>(value), g_variant_new_int32);
    case 'u':
        return made(fits<std::uint32_t>(value), g_variant_new_uint32);
    case 'x':
        return made(fits<std::int64_t>(value), g_variant_new_int64);
    default:
        return made(fits<std::uint64_t>(value), g_variant_new_uint64);
    }
}

Result text_variant(const Json& value, const GVariantType* type, char code) {
    if (!value.is_string()) {
        return wrong(value, type);
    }
    const auto text = value.get<std::string>();
    // GLib wants UTF-8 without a NUL, and says so with a critical and a null; the length form
    // refuses a NUL as well.
    if (g_utf8_validate(text.data(), static_cast<gssize>(text.size()), nullptr) == 0) {
        return wrong(value, type);
    }
    if (code == 'o') {
        return g_variant_is_object_path(text.c_str()) != 0
                   ? Result(own(g_variant_new_object_path(text.c_str())))
                   : wrong(value, type);
    }
    if (code == 'g') {
        return g_variant_is_signature(text.c_str()) != 0
                   ? Result(own(g_variant_new_signature(text.c_str())))
                   : wrong(value, type);
    }
    return own(g_variant_new_string(text.c_str()));
}

Result basic(const Json& value, const GVariantType* type) {
    const char code = *g_variant_type_peek_string(type);
    switch (code) {
    case 'b':
        return value.is_boolean()
                   ? Result(own(g_variant_new_boolean(value.get<bool>() ? TRUE : FALSE)))
                   : wrong(value, type);
    case 'd':
        return value.is_number() ? Result(own(g_variant_new_double(value.get<double>())))
                                 : wrong(value, type);
    case 's':
    case 'o':
    case 'g':
        return text_variant(value, type, code);
    case 'y':
    case 'n':
    case 'q':
    case 'i':
    case 'u':
    case 'x':
    case 't':
        return integer_of(value, type, code);
    default:
        return std::unexpected(std::format("can't send a value of type {}", type_name(type)));
    }
}

// The type a JSON value is sent as inside a `v`.
std::expected<const GVariantType*, std::string> guessed(const Json& value) {
    if (value.is_boolean()) {
        return G_VARIANT_TYPE_BOOLEAN;
    }
    if (value.is_number_integer()) {
        if (fits<std::int32_t>(value)) {
            return G_VARIANT_TYPE_INT32;
        }
        return fits<std::int64_t>(value) ? G_VARIANT_TYPE_INT64 : G_VARIANT_TYPE_UINT64;
    }
    if (value.is_number()) {
        return G_VARIANT_TYPE_DOUBLE;
    }
    if (value.is_string()) {
        return G_VARIANT_TYPE_STRING;
    }
    if (value.is_array()) {
        return G_VARIANT_TYPE("av");
    }
    if (value.is_object()) {
        return G_VARIANT_TYPE_VARDICT;
    }
    return std::unexpected("null can't be sent as a variant");
}

// An object's key as the dictionary's key type: text as it is, a number from its JSON text.
Result dictionary_key(const std::string& key, const GVariantType* type) {
    const char code = *g_variant_type_peek_string(type);
    if (code == 's' || code == 'o' || code == 'g') {
        return basic(Json(key), type);
    }
    const auto parsed = Json::parse(key, nullptr, false);
    return basic(parsed.is_discarded() ? Json(key) : parsed, type);
}

Result array_of(const Json& value, const GVariantType* type) {
    const auto* const element = g_variant_type_element(type);
    std::vector<OwnedVariant> items;
    if (g_variant_type_is_dict_entry(element) != 0) {
        if (!value.is_object()) {
            return std::unexpected(std::format("{} is not an object", shown(value)));
        }
        for (const auto& [key, entry] : value.items()) {
            auto name = dictionary_key(key, g_variant_type_key(element));
            auto inner = from_json(entry, g_variant_type_value(element));
            if (!name) {
                return name;
            }
            if (!inner) {
                return inner;
            }
            items.push_back(own(g_variant_new_dict_entry(name->get(), inner->get())));
        }
    } else {
        if (!value.is_array()) {
            return std::unexpected(std::format("{} is not an array", shown(value)));
        }
        for (const auto& item : value) {
            auto inner = from_json(item, element);
            if (!inner) {
                return inner;
            }
            items.push_back(std::move(*inner));
        }
    }
    std::vector<GVariant*> raw;
    raw.reserve(items.size());
    for (const auto& item : items) {
        raw.push_back(item.get());
    }
    return own(g_variant_new_array(element, raw.data(), raw.size()));
}

Result tuple_of(const Json& value, const GVariantType* type) {
    if (!value.is_array()) {
        return std::unexpected(std::format("{} is not an array", shown(value)));
    }
    std::vector<const GVariantType*> types;
    for (const auto* at = g_variant_type_first(type); at != nullptr; at = g_variant_type_next(at)) {
        types.push_back(at);
    }
    if (value.size() != types.size()) {
        return std::unexpected(std::format("{} doesn't have {} items", shown(value), types.size()));
    }
    std::vector<OwnedVariant> items;
    for (std::size_t i = 0; i < types.size(); ++i) {
        auto inner = from_json(value[i], types[i]);
        if (!inner) {
            return inner;
        }
        items.push_back(std::move(*inner));
    }
    std::vector<GVariant*> raw;
    raw.reserve(items.size());
    for (const auto& item : items) {
        raw.push_back(item.get());
    }
    return own(g_variant_new_tuple(raw.data(), raw.size()));
}

} // namespace

Json to_json(GVariant* value) {
    switch (g_variant_classify(value)) {
    case G_VARIANT_CLASS_BOOLEAN:
        return g_variant_get_boolean(value) != 0;
    case G_VARIANT_CLASS_STRING:
    case G_VARIANT_CLASS_OBJECT_PATH:
    case G_VARIANT_CLASS_SIGNATURE:
        return text_of(value);
    case G_VARIANT_CLASS_VARIANT:
        return to_json(child(value, 0).get());
    case G_VARIANT_CLASS_MAYBE:
        return g_variant_n_children(value) == 0 ? Json(nullptr) : to_json(child(value, 0).get());
    case G_VARIANT_CLASS_ARRAY:
        return g_variant_type_is_dict_entry(g_variant_type_element(g_variant_get_type(value))) != 0
                   ? dictionary(value)
                   : list(value);
    case G_VARIANT_CLASS_TUPLE:
    case G_VARIANT_CLASS_DICT_ENTRY:
        return list(value);
    default:
        return integer(value);
    }
}

std::expected<OwnedVariant, std::string> from_json(const Json& value, const GVariantType* type) {
    if (g_variant_type_is_definite(type) == 0) {
        return std::unexpected(std::format("can't send a value of type {}", type_name(type)));
    }
    if (g_variant_type_is_basic(type) != 0) {
        return basic(value, type);
    }
    if (g_variant_type_equal(type, G_VARIANT_TYPE_VARIANT) != 0) {
        const auto guess = guessed(value);
        if (!guess) {
            return std::unexpected(guess.error());
        }
        auto inner = from_json(value, *guess);
        if (!inner) {
            return inner;
        }
        return own(g_variant_new_variant(inner->get()));
    }
    if (g_variant_type_is_maybe(type) != 0) {
        const auto* const element = g_variant_type_element(type);
        if (value.is_null()) {
            return own(g_variant_new_maybe(element, nullptr));
        }
        auto inner = from_json(value, element);
        if (!inner) {
            return inner;
        }
        return own(g_variant_new_maybe(nullptr, inner->get()));
    }
    if (g_variant_type_is_array(type) != 0) {
        return array_of(value, type);
    }
    if (g_variant_type_is_tuple(type) != 0) {
        return tuple_of(value, type);
    }
    return std::unexpected(std::format("can't send a value of type {}", type_name(type)));
}

std::expected<OwnedVariant, std::string> arguments(std::span<const Json> values,
                                                   std::span<const std::string> signatures) {
    if (values.size() != signatures.size()) {
        const auto count = signatures.size();
        return std::unexpected(std::format("takes {} argument{}, not {}", count,
                                           count == 1 ? "" : "s", values.size()));
    }
    std::vector<OwnedVariant> items;
    for (std::size_t i = 0; i < values.size(); ++i) {
        // `c_str` ends at a NUL, which would let `"i\0(("` pass as `"i"`.
        if (signatures[i].contains('\0') ||
            g_variant_type_string_is_valid(signatures[i].c_str()) == 0) {
            return std::unexpected(std::format("a bad signature: {}", signatures[i]));
        }
        auto item = from_json(values[i], G_VARIANT_TYPE(signatures[i].c_str()));
        if (!item) {
            return item;
        }
        items.push_back(std::move(*item));
    }
    std::vector<GVariant*> raw;
    raw.reserve(items.size());
    for (const auto& item : items) {
        raw.push_back(item.get());
    }
    return own(g_variant_new_tuple(raw.data(), raw.size()));
}

std::vector<Json> results(GVariant* reply) {
    std::vector<Json> values;
    const gsize count = g_variant_n_children(reply);
    values.reserve(count);
    for (gsize i = 0; i < count; ++i) {
        values.push_back(to_json(child(reply, i).get()));
    }
    return values;
}

} // namespace lunebar::platform::dbus
