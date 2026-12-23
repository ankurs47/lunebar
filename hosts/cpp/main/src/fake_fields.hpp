#pragma once

#include "lunebar/contract/value.hpp"

#include <algorithm>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::app {

/// The text of `value`'s field `key`; none when it is missing or not text.
[[nodiscard]] inline std::optional<std::string> text(const contract::Value& value,
                                                     std::string_view key) {
    const auto found = value.get(key).as_str();
    return found ? std::optional(std::string(*found)) : std::nullopt;
}

/// The texts of `value`'s list field `key`; those that are not text are left out.
[[nodiscard]] inline std::vector<std::string> texts(const contract::Value& value,
                                                    std::string_view key) {
    std::vector<std::string> found;
    for (const auto& item : value.get(key).items()) {
        if (const auto each = item.as_str()) {
            found.emplace_back(*each);
        }
    }
    return found;
}

/// The listed name `value` says, so a snapshot's text is always one of the known ones.
[[nodiscard]] inline std::string_view known(const contract::Value& value,
                                            std::span<const std::string_view> names,
                                            std::string_view otherwise) {
    const auto text = value.as_str();
    const auto found = text ? std::ranges::find(names, *text) : names.end();
    return found == names.end() ? otherwise : *found;
}

} // namespace lunebar::app
