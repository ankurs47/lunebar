#pragma once

#include <algorithm>
#include <functional>
#include <iterator>
#include <memory>
#include <ranges>
#include <utility>

namespace lunebar::core {

/// Appends `value` to `values` unless an equal element is there. Whether it was appended.
template <typename Container, typename Value> bool push_unique(Container& values, Value&& value) {
    if (std::ranges::contains(values, value)) {
        return false;
    }
    values.push_back(std::forward<Value>(value));
    return true;
}

/// The first element of `range` for which `matches` holds, or null.
template <std::ranges::input_range Range, typename Predicate>
[[nodiscard]] auto* find_ptr_if(Range&& range, Predicate matches) {
    const auto found = std::ranges::find_if(range, std::move(matches));
    return found == std::ranges::end(range) ? nullptr : std::addressof(*found);
}

/// The first element of `range` whose `projection` equals `value`, or null.
template <std::ranges::input_range Range, typename Value, typename Projection = std::identity>
[[nodiscard]] auto* find_ptr(Range&& range, const Value& value, Projection projection = {}) {
    const auto found = std::ranges::find(range, value, std::move(projection));
    return found == std::ranges::end(range) ? nullptr : std::addressof(*found);
}

/// The value `map` holds for `key`, or null. For a map, a set of pairs or any `find` container
/// with `second` values.
template <typename Map, typename Key> [[nodiscard]] auto* find_mapped(Map& map, const Key& key) {
    const auto found = map.find(key);
    return found == map.end() ? nullptr : std::addressof(found->second);
}

} // namespace lunebar::core
