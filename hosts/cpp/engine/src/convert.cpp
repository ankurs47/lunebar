#include "convert.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/types.hpp"

#include <format>
#include <optional>
#include <ranges>
#include <string>

namespace lunebar::engine {

namespace {

using contract::Value;
using contract::ValueArray;
using contract::ValueObject;

// Plain values nest this deep at most; a deeper (or cyclic) one is an error, not a stack overflow.
constexpr int kMaxDepth = 64;

[[noreturn]] void cannot_pass(const std::string& what) {
    throw core::Error::invalid_argument(what);
}

// Clears the exception a failed engine call left pending.
void discard_exception(JSContext* ctx) noexcept {
    JS_FreeValue(ctx, JS_GetException(ctx));
}

[[noreturn]] void failed_read(JSContext* ctx, std::string_view what) {
    discard_exception(ctx);
    cannot_pass(std::format("can't read {}", what));
}

Value from_js_at(JSContext* ctx, JSValueConst value, int depth);

std::string_view type_name(JSValueConst value) noexcept {
    if (JS_IsSymbol(value)) {
        return "symbol";
    }
    return JS_IsBigInt(value) ? "bigint" : "value";
}

// A null, boolean, number or string; nullopt for anything else.
std::optional<Value> scalar(JSContext* ctx, JSValueConst value) {
    if (JS_IsNull(value) || JS_IsUndefined(value)) {
        return Value();
    }
    if (JS_IsBool(value)) {
        return Value(JS_VALUE_GET_BOOL(value) != 0);
    }
    if (JS_VALUE_GET_TAG(value) == JS_TAG_INT) {
        return Value(static_cast<std::int64_t>(JS_VALUE_GET_INT(value)));
    }
    if (JS_IsNumber(value)) {
        double number = 0;
        if (JS_ToFloat64(ctx, &number, value) < 0) {
            failed_read(ctx, "a number");
        }
        return Value(number);
    }
    if (JS_IsString(value)) {
        const JsText text(ctx, value);
        if (text.failed()) {
            failed_read(ctx, "a string");
        }
        return Value(text.view());
    }
    return std::nullopt;
}

Value array_from_js(JSContext* ctx, JSValueConst array, int depth) {
    std::int64_t length = 0;
    if (JS_GetLength(ctx, array, &length) < 0) {
        failed_read(ctx, "an array's length");
    }
    ValueArray items;
    for (std::int64_t i = 0; i < length; ++i) {
        const JsRef item(ctx, JS_GetPropertyUint32(ctx, array, static_cast<std::uint32_t>(i)));
        if (item.is_exception()) {
            failed_read(ctx, "an array element");
        }
        items.push_back(from_js_at(ctx, item.get(), depth + 1));
    }
    return {std::move(items)};
}

// Frees the property table `JS_GetOwnPropertyNames` allocated.
class PropertyNames {
public:
    PropertyNames(JSContext* ctx, JSValueConst object) : ctx_(ctx) {
        constexpr int flags = JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY;
        if (JS_GetOwnPropertyNames(ctx, &table_, &size_, object, flags) < 0) {
            failed_read(ctx, "an object's properties");
        }
    }
    ~PropertyNames() { JS_FreePropertyEnum(ctx_, table_, size_); }
    PropertyNames(const PropertyNames&) = delete;
    PropertyNames& operator=(const PropertyNames&) = delete;

    [[nodiscard]] std::span<const JSPropertyEnum> atoms() const noexcept { return {table_, size_}; }

private:
    JSContext* ctx_;
    JSPropertyEnum* table_ = nullptr;
    std::uint32_t size_ = 0;
};

std::string key_of(JSContext* ctx, JSAtom atom) {
    const JsRef name(ctx, JS_AtomToString(ctx, atom));
    const JsText text(ctx, name.get());
    if (text.failed()) {
        failed_read(ctx, "a property name");
    }
    return std::string(text.view());
}

Value object_from_js(JSContext* ctx, JSValueConst object, int depth) {
    const PropertyNames names(ctx, object);
    ValueObject fields;
    for (const auto& entry : names.atoms()) {
        const JsRef field(ctx, JS_GetProperty(ctx, object, entry.atom));
        if (field.is_exception()) {
            failed_read(ctx, "a property");
        }
        fields.emplace_back(key_of(ctx, entry.atom), from_js_at(ctx, field.get(), depth + 1));
    }
    return {std::move(fields)};
}

Value from_js_at(JSContext* ctx, JSValueConst value, int depth) {
    if (depth > kMaxDepth) {
        cannot_pass(std::format("a value nested more than {} deep (or a cycle)", kMaxDepth));
    }
    if (auto plain = scalar(ctx, value)) {
        return std::move(*plain);
    }
    if (JS_IsArray(value)) {
        return array_from_js(ctx, value, depth);
    }
    if (JS_IsFunction(ctx, value)) {
        cannot_pass("a function can't cross to the host; pass a callback id");
    }
    if (JS_IsObject(value)) {
        return object_from_js(ctx, value, depth);
    }
    cannot_pass(std::format("can't pass a {}", type_name(value)));
}

JsRef checked(JSContext* ctx, JSValue made) {
    JsRef ref(ctx, made);
    if (ref.is_exception()) {
        discard_exception(ctx);
        throw core::Error::failed("the JS engine could not build a value");
    }
    return ref;
}

JsRef array_to_js(JSContext* ctx, const ValueArray& items) {
    auto array = checked(ctx, JS_NewArray(ctx));
    for (const auto [index, value] : std::views::enumerate(items)) {
        auto item = to_js(ctx, value);
        if (JS_SetPropertyUint32(ctx, array.get(), static_cast<std::uint32_t>(index),
                                 item.release()) < 0) {
            discard_exception(ctx);
            throw core::Error::failed("the JS engine could not build an array");
        }
    }
    return array;
}

JsRef object_to_js(JSContext* ctx, const ValueObject& fields) {
    auto object = checked(ctx, JS_NewObject(ctx));
    for (const auto& [key, field] : fields) {
        // The value first: building it may throw, and the atom must not leak then.
        auto item = to_js(ctx, field);
        const JsAtom atom(ctx, key);
        // An own property even for `__proto__`, which a plain set would turn into a prototype.
        const int status = atom.null() ? -1
                                       : JS_DefinePropertyValue(ctx, object.get(), atom.get(),
                                                                item.release(), JS_PROP_C_W_E);
        if (status < 0) {
            discard_exception(ctx);
            throw core::Error::failed("the JS engine could not build an object");
        }
    }
    return object;
}

JsRef string_to_js(JSContext* ctx, std::string_view text) {
    return checked(ctx, JS_NewStringLen(ctx, text.data(), text.size()));
}

JsRef json_to_js(JSContext* ctx, const std::string& text) {
    return checked(ctx, JS_ParseJSON(ctx, text.c_str(), text.size(), "<json>"));
}

} // namespace

Value from_js(JSContext* ctx, JSValueConst value) {
    return from_js_at(ctx, value, 0);
}

JsRef to_js(JSContext* ctx, const Value& value) {
    using core::Overloaded;
    return std::visit(
        Overloaded{
            [&](std::monostate) { return JsRef(ctx, JS_NULL); },
            [&](bool b) { return JsRef(ctx, JS_NewBool(ctx, b)); },
            [&](std::int64_t i) { return JsRef(ctx, JS_NewInt64(ctx, i)); },
            [&](double d) { return JsRef(ctx, JS_NewFloat64(ctx, d)); },
            [&](const std::string& s) { return string_to_js(ctx, s); },
            [&](const contract::JsonText& json) { return json_to_js(ctx, json.text); },
            [&](const ValueArray& items) { return array_to_js(ctx, items); },
            [&](const ValueObject& fields) { return object_to_js(ctx, fields); },
        },
        value.data);
}

} // namespace lunebar::engine
