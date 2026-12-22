#pragma once

#include "lunebar/core/error.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace lunebar::core {

template <class... Ts> struct Overloaded : Ts... {
    using Ts::operator()...;
};

/// Transparent string hash for zero-copy `std::string_view` lookups in `std::unordered_map`.
struct StringHash {
    using is_transparent = void;

    [[nodiscard]] std::size_t operator()(std::string_view sv) const noexcept {
        return std::hash<std::string_view>{}(sv);
    }
    [[nodiscard]] std::size_t operator()(const std::string& s) const noexcept {
        return std::hash<std::string_view>{}(s);
    }
    [[nodiscard]] std::size_t operator()(const char* s) const noexcept {
        return std::hash<std::string_view>{}(s);
    }
};

/// Pre-serialized JSON text that the JS engine parses directly into a JS value (`host.md`).
struct JsonText {
    std::string text;
    [[nodiscard]] bool operator==(const JsonText&) const = default;
};

struct Value;

using ValueArray = std::vector<Value>;
using ValueObject = std::vector<std::pair<std::string, Value>>;

/// Plain value crossing the host–JS boundary (`host.md`, "Values").
struct Value {
    using Storage = std::variant<std::monostate, bool, std::int64_t, double, std::string, JsonText,
                                 ValueArray, ValueObject>;

    Storage data;

    Value() = default;
    Value(std::nullptr_t) : data(std::monostate{}) {}
    Value(bool v) : data(v) {}
    Value(std::int32_t v) : data(static_cast<std::int64_t>(v)) {}
    Value(std::uint32_t v) : data(static_cast<std::int64_t>(v)) {}
    Value(std::int64_t v) : data(v) {}
    Value(double v) : data(v) {}
    Value(std::string v) : data(std::move(v)) {}
    Value(std::string_view v) : data(std::string(v)) {}
    Value(const char* v) : data(std::string(v)) {}
    Value(JsonText v) : data(std::move(v)) {}
    Value(ValueArray v) : data(std::move(v)) {}
    Value(ValueObject v) : data(std::move(v)) {}

    [[nodiscard]] static Value object(ValueObject fields = {}) { return Value(std::move(fields)); }
    [[nodiscard]] static Value array(ValueArray items = {}) { return Value(std::move(items)); }
    [[nodiscard]] static Value json(std::string raw) { return Value(JsonText{std::move(raw)}); }

    [[nodiscard]] bool is_null() const noexcept {
        return std::holds_alternative<std::monostate>(data);
    }
    [[nodiscard]] std::optional<bool> as_bool() const noexcept;
    [[nodiscard]] std::optional<std::int64_t> as_i64() const noexcept;
    [[nodiscard]] std::optional<std::uint32_t> as_u32() const noexcept;
    [[nodiscard]] std::optional<double> as_f64() const noexcept;
    [[nodiscard]] std::optional<std::string_view> as_str() const noexcept;
    [[nodiscard]] std::optional<std::string_view> as_json() const noexcept;
    [[nodiscard]] const ValueArray* as_array() const noexcept;
    [[nodiscard]] const ValueObject* as_object() const noexcept;

    [[nodiscard]] const Value& get(std::string_view key) const noexcept;
    [[nodiscard]] std::span<const Value> items() const noexcept;
    [[nodiscard]] std::string_view kind() const noexcept;

    [[nodiscard]] bool operator==(const Value&) const = default;
};

[[nodiscard]] Value error_to_value(const Error& err);

/// Typed positional argument parser for host functions (`contract/host.json`).
class Args {
public:
    Args(std::string_view fn_name, std::span<const Value> values) noexcept
        : fn_name_(fn_name), values_(values) {}

    [[nodiscard]] const Value& get(std::size_t index) const noexcept;
    [[nodiscard]] std::span<const Value> rest(std::size_t index) const noexcept;

    [[nodiscard]] std::uint32_t u32(std::size_t index) const;
    [[nodiscard]] std::optional<std::uint32_t> opt_u32(std::size_t index) const;
    [[nodiscard]] std::int64_t i64(std::size_t index) const;
    [[nodiscard]] double f64(std::size_t index) const;
    [[nodiscard]] bool bool_val(std::size_t index) const;
    [[nodiscard]] std::optional<bool> opt_bool(std::size_t index) const;
    [[nodiscard]] std::string string(std::size_t index) const;
    [[nodiscard]] std::optional<std::string> opt_string(std::size_t index) const;
    [[nodiscard]] std::vector<std::string> strings(std::size_t index) const;
    [[nodiscard]] std::vector<std::pair<std::string, std::string>>
    string_map(std::size_t index) const;
    [[nodiscard]] std::span<const Value> list(std::size_t index) const;

private:
    [[noreturn]] void expected(std::size_t index, std::string_view want, const Value& got) const;

    std::string_view fn_name_;
    std::span<const Value> values_;
};

} // namespace lunebar::core
