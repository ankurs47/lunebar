#include "lunebar/contract/value.hpp"

#include <cmath>
#include <format>
#include <limits>
#include <utility>

namespace lunebar::contract {

namespace {

constexpr double min_i64 = -9223372036854775808.0;          // -2^63
constexpr double max_i64_exclusive = 9223372036854775808.0; // +2^63

} // namespace

std::optional<bool> Value::as_bool() const noexcept {
    if (const auto* b = std::get_if<bool>(&data)) {
        return *b;
    }
    return std::nullopt;
}

std::optional<std::int64_t> Value::as_i64() const noexcept {
    if (const auto* i = std::get_if<std::int64_t>(&data)) {
        return *i;
    }
    if (const auto* d = std::get_if<double>(&data); d != nullptr && std::isfinite(*d) &&
                                                    std::trunc(*d) == *d && *d >= min_i64 &&
                                                    *d < max_i64_exclusive) {
        return static_cast<std::int64_t>(*d);
    }
    return std::nullopt;
}

std::optional<std::uint32_t> Value::as_u32() const noexcept {
    return as_i64().and_then([](std::int64_t v) -> std::optional<std::uint32_t> {
        if (v < 0 || std::cmp_greater(v, std::numeric_limits<std::uint32_t>::max())) {
            return std::nullopt;
        }
        return static_cast<std::uint32_t>(v);
    });
}

std::optional<double> Value::as_f64() const noexcept {
    if (const auto* d = std::get_if<double>(&data)) {
        return *d;
    }
    if (const auto* i = std::get_if<std::int64_t>(&data)) {
        return static_cast<double>(*i);
    }
    return std::nullopt;
}

std::optional<std::string_view> Value::as_str() const noexcept {
    if (const auto* s = std::get_if<std::string>(&data)) {
        return std::string_view(*s);
    }
    return std::nullopt;
}

std::optional<std::string_view> Value::as_json() const noexcept {
    if (const auto* j = std::get_if<JsonText>(&data)) {
        return std::string_view(j->text);
    }
    return std::nullopt;
}

const ValueArray* Value::as_array() const noexcept {
    return std::get_if<ValueArray>(&data);
}

const ValueObject* Value::as_object() const noexcept {
    return std::get_if<ValueObject>(&data);
}

const Value& Value::get(std::string_view key) const noexcept {
    static const Value null_value{};
    const auto* obj = as_object();
    if (obj == nullptr) {
        return null_value;
    }
    for (const auto& [k, v] : *obj) {
        if (k == key) {
            return v;
        }
    }
    return null_value;
}

std::span<const Value> Value::items() const noexcept {
    const auto* arr = as_array();
    if (arr == nullptr) {
        return {};
    }
    return *arr;
}

std::string_view Value::kind() const noexcept {
    switch (data.index()) {
    case 0:
        return "null";
    case 1:
        return "a boolean";
    case 2:
    case 3:
        return "a number";
    case 4:
        return "a string";
    case 5:
        return "a JSON value";
    case 6:
        return "an array";
    case 7:
        return "an object";
    default:
        return "null";
    }
}

Value error_to_value(const HostError& err) {
    return Value::object({
        {"name", Value(err.js_name())},
        {"message", Value(std::string(err.what()))},
        {"reason", Value(err.reason())},
    });
}

const Value& Args::get(std::size_t index) const noexcept {
    static const Value null_value{};
    if (index >= values_.size()) {
        return null_value;
    }
    return values_[index];
}

std::span<const Value> Args::rest(std::size_t index) const noexcept {
    if (index >= values_.size()) {
        return {};
    }
    return values_.subspan(index);
}

void Args::expected(std::size_t index, std::string_view want, const Value& got) const {
    fail_host(HostErrorKind::Invalid, "{}: argument {}: expected {}, got {}", fn_name_, index + 1,
              want, got.kind());
}

std::uint32_t Args::u32(std::size_t index) const {
    const auto& v = get(index);
    if (auto n = v.as_u32()) {
        return *n;
    }
    expected(index, "a non-negative 32-bit integer", v);
}

std::optional<std::uint32_t> Args::opt_u32(std::size_t index) const {
    const auto& v = get(index);
    if (v.is_null()) {
        return std::nullopt;
    }
    return u32(index);
}

std::int64_t Args::i64(std::size_t index) const {
    const auto& v = get(index);
    if (auto n = v.as_i64()) {
        return *n;
    }
    expected(index, "an integer", v);
}

double Args::f64(std::size_t index) const {
    const auto& v = get(index);
    if (auto n = v.as_f64()) {
        return *n;
    }
    expected(index, "a number", v);
}

bool Args::bool_val(std::size_t index) const {
    const auto& v = get(index);
    if (auto b = v.as_bool()) {
        return *b;
    }
    expected(index, "a boolean", v);
}

std::optional<bool> Args::opt_bool(std::size_t index) const {
    const auto& v = get(index);
    if (v.is_null()) {
        return std::nullopt;
    }
    return bool_val(index);
}

std::string Args::string(std::size_t index) const {
    const auto& v = get(index);
    if (auto s = v.as_str()) {
        return std::string(*s);
    }
    expected(index, "a string", v);
}

std::optional<std::string> Args::opt_string(std::size_t index) const {
    const auto& v = get(index);
    if (v.is_null()) {
        return std::nullopt;
    }
    return string(index);
}

std::vector<std::string> Args::strings(std::size_t index) const {
    const auto& v = get(index);
    const auto* arr = v.as_array();
    if (arr == nullptr) {
        expected(index, "an array of strings", v);
    }
    std::vector<std::string> out;
    out.reserve(arr->size());
    for (const auto& item : *arr) {
        auto s = item.as_str();
        if (!s.has_value()) {
            expected(index, "an array of strings", item);
        }
        out.emplace_back(*s);
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> Args::string_map(std::size_t index) const {
    const auto& v = get(index);
    const auto* obj = v.as_object();
    if (obj == nullptr) {
        expected(index, "an object of strings", v);
    }
    std::vector<std::pair<std::string, std::string>> out;
    out.reserve(obj->size());
    for (const auto& [k, val] : *obj) {
        auto s = val.as_str();
        if (!s.has_value()) {
            expected(index, "an object of strings", val);
        }
        out.emplace_back(k, std::string(*s));
    }
    return out;
}

std::span<const Value> Args::list(std::size_t index) const {
    const auto& v = get(index);
    if (const auto* arr = v.as_array()) {
        return *arr;
    }
    expected(index, "an array", v);
}

} // namespace lunebar::contract
