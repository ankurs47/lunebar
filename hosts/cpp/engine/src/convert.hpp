#pragma once

#include "lunebar/contract/value.hpp"

#include "js_ref.hpp"

namespace lunebar::engine {

/// A JS value as a plain `Value`. Throws `core::Error` (`InvalidArgument`) for what cannot cross: a
/// function, symbol or BigInt, or a value nested more than 64 deep (or a cycle).
[[nodiscard]] contract::Value from_js(JSContext* ctx, JSValueConst value);

/// A plain `Value` as a JS value. Throws `core::Error` (`Failed`) when the engine cannot build it.
[[nodiscard]] JsRef to_js(JSContext* ctx, const contract::Value& value);

} // namespace lunebar::engine
