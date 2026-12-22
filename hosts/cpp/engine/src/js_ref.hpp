#pragma once

#include <quickjs.h>

#include <string_view>
#include <utility>

namespace lunebar::engine {

/// An owned reference to a JS value; it must be released (destroyed) before its context.
class JsRef {
public:
    JsRef() = default;
    /// Takes ownership of `owned`.
    JsRef(JSContext* ctx, JSValue owned) noexcept : ctx_(ctx), value_(owned) {}
    ~JsRef() { reset(); }

    JsRef(const JsRef&) = delete;
    JsRef& operator=(const JsRef&) = delete;
    JsRef(JsRef&& other) noexcept
        : ctx_(std::exchange(other.ctx_, nullptr)),
          value_(std::exchange(other.value_, JS_UNDEFINED)) {}
    JsRef& operator=(JsRef&& other) noexcept {
        if (this != &other) {
            reset();
            ctx_ = std::exchange(other.ctx_, nullptr);
            value_ = std::exchange(other.value_, JS_UNDEFINED);
        }
        return *this;
    }

    /// A new reference to `borrowed`.
    [[nodiscard]] static JsRef duplicate(JSContext* ctx, JSValueConst borrowed) noexcept {
        return {ctx, JS_DupValue(ctx, borrowed)};
    }

    [[nodiscard]] JSValueConst get() const noexcept { return value_; }
    [[nodiscard]] bool is_exception() const noexcept { return JS_IsException(value_); }
    [[nodiscard]] bool empty() const noexcept { return ctx_ == nullptr; }

    /// Gives the value up without freeing it; the caller owns it.
    [[nodiscard]] JSValue release() noexcept {
        ctx_ = nullptr;
        return std::exchange(value_, JS_UNDEFINED);
    }

    void reset() noexcept {
        if (ctx_ != nullptr) {
            JS_FreeValue(ctx_, value_);
        }
        ctx_ = nullptr;
        value_ = JS_UNDEFINED;
    }

private:
    JSContext* ctx_ = nullptr;
    JSValue value_ = JS_UNDEFINED;
};

/// A property name made from UTF-8 text, freed with it. `null()` when the engine could not make it.
class JsAtom {
public:
    JsAtom(JSContext* ctx, std::string_view name) noexcept
        : ctx_(ctx), atom_(JS_NewAtomLen(ctx, name.data(), name.size())) {}
    ~JsAtom() { JS_FreeAtom(ctx_, atom_); }

    JsAtom(const JsAtom&) = delete;
    JsAtom& operator=(const JsAtom&) = delete;

    [[nodiscard]] JSAtom get() const noexcept { return atom_; }
    [[nodiscard]] bool null() const noexcept { return atom_ == JS_ATOM_NULL; }

private:
    JSContext* ctx_;
    JSAtom atom_;
};

/// A JS string's UTF-8 text. It is null when the conversion threw, leaving that exception pending.
class JsText {
public:
    JsText(JSContext* ctx, JSValueConst value) noexcept : ctx_(ctx) {
        text_ = JS_ToCStringLen(ctx, &size_, value);
    }
    ~JsText() {
        if (text_ != nullptr) {
            JS_FreeCString(ctx_, text_);
        }
    }

    JsText(const JsText&) = delete;
    JsText& operator=(const JsText&) = delete;

    [[nodiscard]] bool failed() const noexcept { return text_ == nullptr; }
    [[nodiscard]] std::string_view view() const noexcept {
        return text_ == nullptr ? std::string_view{} : std::string_view(text_, size_);
    }

private:
    JSContext* ctx_;
    const char* text_ = nullptr;
    std::size_t size_ = 0;
};

} // namespace lunebar::engine
