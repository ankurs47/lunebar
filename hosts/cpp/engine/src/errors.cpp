#include "errors.hpp"

#include <charconv>
#include <string>

namespace lunebar::engine {

namespace {

using contract::JsError;

// The text of `object[key]`, nullopt when it is missing or cannot be converted.
std::optional<std::string> text_of(JSContext* ctx, JSValueConst object, const char* key) {
    const JsRef property(ctx, JS_GetPropertyStr(ctx, object, key));
    if (property.is_exception() || JS_IsUndefined(property.get())) {
        if (property.is_exception()) {
            JS_FreeValue(ctx, JS_GetException(ctx));
        }
        return std::nullopt;
    }
    const JsText text(ctx, property.get());
    if (text.failed()) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return std::nullopt;
    }
    return std::string(text.view());
}

std::optional<std::uint32_t> as_line(const std::optional<std::string>& text) {
    std::uint32_t line = 0;
    if (!text ||
        std::from_chars(text->data(), text->data() + text->size(), line).ec != std::errc{}) {
        return std::nullopt;
    }
    return line;
}

JsError error_object(JSContext* ctx, JSValueConst object) {
    JsError error;
    error.name = text_of(ctx, object, "name").value_or("Error");
    error.message = text_of(ctx, object, "message").value_or("");
    error.stack = text_of(ctx, object, "stack").value_or("");
    const auto file = text_of(ctx, object, "fileName");
    if (const auto line = as_line(text_of(ctx, object, "lineNumber")); file && line) {
        error.file = file;
        error.line = *line;
    } else if (auto frame = contract::top_frame(error.stack)) {
        error.file = std::move(frame->file);
        error.line = frame->line;
    }
    return error;
}

} // namespace

JsError error_of(JSContext* ctx, JSValueConst thrown) {
    if (!JS_IsObject(thrown) || JS_IsFunction(ctx, thrown)) {
        const JsText text(ctx, thrown);
        if (text.failed()) {
            JS_FreeValue(ctx, JS_GetException(ctx));
        }
        return JsError::plain("threw " + std::string(text.view()));
    }
    return error_object(ctx, thrown);
}

JsError take_exception(JSContext* ctx) {
    const JsRef thrown(ctx, JS_GetException(ctx));
    return error_of(ctx, thrown.get());
}

JSValue throw_named(JSContext* ctx, std::string_view name, std::string_view message) {
    if (JS_HasException(ctx)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
    }
    const std::string text(message);
    if (name == "TypeError") {
        return JS_ThrowTypeError(ctx, "%s", text.c_str());
    }
    JSValue error = JS_NewError(ctx);
    const JSValue made = JS_NewStringLen(ctx, text.data(), text.size());
    JS_DefinePropertyValueStr(ctx, error, "message", made, JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    const JSValue kind = JS_NewStringLen(ctx, name.data(), name.size());
    JS_DefinePropertyValueStr(ctx, error, "name", kind, JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    return JS_Throw(ctx, error);
}

JSValue throw_host_error(JSContext* ctx, const contract::HostError& error) {
    return throw_named(ctx, error.js_name(), error.what());
}

} // namespace lunebar::engine
