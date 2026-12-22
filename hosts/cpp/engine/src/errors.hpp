#pragma once

#include "lunebar/contract/host_error.hpp"
#include "lunebar/contract/js_error.hpp"

#include "js_ref.hpp"

#include <string_view>

namespace lunebar::engine {

/// A thrown value taken apart: an Error's name, message and stack, anything else as text.
[[nodiscard]] contract::JsError error_of(JSContext* ctx, JSValueConst thrown);

/// Takes the pending exception off the context and returns it as a `JsError`.
[[nodiscard]] contract::JsError take_exception(JSContext* ctx);

/// Throws an Error named `name` into JS (a real `TypeError` for that name); the result is what a
/// host function returns.
[[nodiscard]] JSValue throw_named(JSContext* ctx, std::string_view name, std::string_view message);

[[nodiscard]] JSValue throw_host_error(JSContext* ctx, const contract::HostError& error);

} // namespace lunebar::engine
