#pragma once

#include "lunebar/contract/host_error.hpp"
#include "lunebar/contract/value.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace lunebar::contract {

[[nodiscard]] inline Value to_value(const Value& v) {
    return v;
}
[[nodiscard]] inline Value to_value(Value&& v) {
    return std::move(v);
}
[[nodiscard]] inline Value to_value(bool v) {
    return Value(v);
}
[[nodiscard]] inline Value to_value(std::uint32_t v) {
    return Value(v);
}
[[nodiscard]] inline Value to_value(std::int64_t v) {
    return Value(v);
}
[[nodiscard]] inline Value to_value(double v) {
    return Value(v);
}
[[nodiscard]] inline Value to_value(const std::string& v) {
    return Value(v);
}
[[nodiscard]] inline Value to_value(std::string_view v) {
    return Value(v);
}
[[nodiscard]] inline Value to_value(const ValueObject& v) {
    return Value(v);
}
[[nodiscard]] inline Value to_value(const std::vector<std::pair<std::string, std::string>>& v) {
    ValueObject out;
    out.reserve(v.size());
    for (const auto& [k, val] : v) {
        out.emplace_back(k, Value(val));
    }
    return Value::object(std::move(out));
}

template <typename T> [[nodiscard]] Value to_value(const std::optional<T>& v);
template <typename T> [[nodiscard]] Value to_value(const std::vector<T>& items);

template <typename T> [[nodiscard]] Value to_value(const std::optional<T>& v) {
    if (!v.has_value()) {
        return Value{};
    }
    return to_value(*v);
}

template <typename T> [[nodiscard]] Value to_value(const std::vector<T>& items) {
    ValueArray out;
    out.reserve(items.size());
    for (const auto& item : items) {
        out.push_back(to_value(item));
    }
    return Value::array(std::move(out));
}

[[nodiscard]] inline Value from_value(const Value& v, std::type_identity<Value>, std::string_view) {
    return v;
}

[[nodiscard]] inline bool from_value(const Value& v, std::type_identity<bool>,
                                     std::string_view ctx) {
    if (auto b = v.as_bool()) {
        return *b;
    }
    fail_host(HostErrorKind::Invalid, "{}: expected a boolean, got {}", ctx, v.kind());
}

[[nodiscard]] inline std::uint32_t from_value(const Value& v, std::type_identity<std::uint32_t>,
                                              std::string_view ctx) {
    if (auto n = v.as_u32()) {
        return *n;
    }
    fail_host(HostErrorKind::Invalid, "{}: expected a non-negative 32-bit integer, got {}", ctx,
              v.kind());
}

[[nodiscard]] inline std::int64_t from_value(const Value& v, std::type_identity<std::int64_t>,
                                             std::string_view ctx) {
    if (auto n = v.as_i64()) {
        return *n;
    }
    fail_host(HostErrorKind::Invalid, "{}: expected an integer, got {}", ctx, v.kind());
}

[[nodiscard]] inline double from_value(const Value& v, std::type_identity<double>,
                                       std::string_view ctx) {
    if (auto n = v.as_f64()) {
        return *n;
    }
    fail_host(HostErrorKind::Invalid, "{}: expected a number, got {}", ctx, v.kind());
}

[[nodiscard]] inline std::string from_value(const Value& v, std::type_identity<std::string>,
                                            std::string_view ctx) {
    if (auto s = v.as_str()) {
        return std::string(*s);
    }
    fail_host(HostErrorKind::Invalid, "{}: expected a string, got {}", ctx, v.kind());
}

[[nodiscard]] inline ValueObject from_value(const Value& v, std::type_identity<ValueObject>,
                                            std::string_view ctx) {
    const auto* obj = v.as_object();
    if (obj == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());
    }
    return *obj;
}

[[nodiscard]] inline std::vector<std::pair<std::string, std::string>>
from_value(const Value& v, std::type_identity<std::vector<std::pair<std::string, std::string>>>,
           std::string_view ctx) {
    const auto* obj = v.as_object();
    if (obj == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an object of strings, got {}", ctx,
                  v.kind());
    }
    std::vector<std::pair<std::string, std::string>> out;
    out.reserve(obj->size());
    for (const auto& [k, val] : *obj) {
        auto s = val.as_str();
        if (!s.has_value()) {
            fail_host(HostErrorKind::Invalid, "{}.{}: expected a string, got {}", ctx, k,
                      val.kind());
        }
        out.emplace_back(k, std::string(*s));
    }
    return out;
}

template <typename T> [[nodiscard]] T from_value_as(const Value& v, std::string_view ctx = "value");

template <typename T>
[[nodiscard]] std::optional<T> from_value(const Value& v, std::type_identity<std::optional<T>>,
                                          std::string_view ctx) {
    if (v.is_null()) {
        return std::nullopt;
    }
    return from_value_as<T>(v, ctx);
}

template <typename T>
[[nodiscard]] std::vector<T> from_value(const Value& v, std::type_identity<std::vector<T>>,
                                        std::string_view ctx) {
    const auto* arr = v.as_array();
    if (arr == nullptr) {
        fail_host(HostErrorKind::Invalid, "{}: expected an array, got {}", ctx, v.kind());
    }
    std::vector<T> out;
    out.reserve(arr->size());
    for (const auto& item : *arr) {
        out.push_back(from_value_as<T>(item, ctx));
    }
    return out;
}

template <typename T> [[nodiscard]] T from_value_as(const Value& v, std::string_view ctx) {
    return from_value(v, std::type_identity<T>{}, ctx);
}

/// Non-throwing `std::expected` variant of `from_value_as<T>` for hot-path probes and monadic
/// chaining (`.and_then`, `.transform`, `.or_else`).
template <typename T>
[[nodiscard]] HostResult<T> try_from_value(const Value& v, std::string_view ctx = "value") {
    try {
        return from_value_as<T>(v, ctx);
    } catch (const HostError& err) {
        return std::unexpected(err);
    }
}

} // namespace lunebar::contract
