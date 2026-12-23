#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lunebar::core {

/// Name and value strings in order: HTTP and WebSocket headers (a name can repeat), a process's
/// environment, an app's actions. A list of pairs, not a map: there is no lookup by name, and
/// order and repeats are kept.
using StringPairs = std::vector<std::pair<std::string, std::string>>;

template <class... Ts> struct Overloaded : Ts... {
    using Ts::operator()...;
};

/// Transparent string hash for zero-copy `std::string_view` lookups in `std::unordered_map`.
struct StringHash {
    using is_transparent = void;

    [[nodiscard]] static std::size_t operator()(std::string_view sv) noexcept {
        return std::hash<std::string_view>{}(sv);
    }
    [[nodiscard]] static std::size_t operator()(const std::string& s) noexcept {
        return std::hash<std::string_view>{}(s);
    }
    [[nodiscard]] static std::size_t operator()(const char* s) noexcept {
        return std::hash<std::string_view>{}(s);
    }
};

} // namespace lunebar::core
