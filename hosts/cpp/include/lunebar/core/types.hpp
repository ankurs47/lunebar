#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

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

} // namespace lunebar::core
