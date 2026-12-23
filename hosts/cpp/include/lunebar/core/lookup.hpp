#pragma once

#include <algorithm>
#include <functional>
#include <iterator>
#include <memory>
#include <ranges>
#include <type_traits>
#include <utility>

namespace lunebar::core {

/// Appends `value` to `values` unless an equal element is there. Whether it was appended. The
/// element is constructed from `value` only when it is appended, so a `std::string_view` can stand
/// for a `std::string` without allocating for a repeat.
template <typename Container, typename Value> bool push_unique(Container& values, Value&& value) {
    if (std::ranges::contains(values, value)) {
        return false;
    }
    values.emplace_back(std::forward<Value>(value));
    return true;
}

/// The first element of `range` for which `matches` holds, or null. `range` has to outlive the
/// pointer, so a temporary is rejected.
template <std::ranges::forward_range Range, typename Predicate>
    requires std::ranges::borrowed_range<Range>
[[nodiscard]] auto* find_ptr_if(Range&& range, Predicate matches) {
    const auto found = std::ranges::find_if(range, std::move(matches));
    return found == std::ranges::end(range) ? nullptr : std::addressof(*found);
}

/// The first element of `range` whose `projection` equals `value`, or null. `range` has to outlive
/// the pointer, so a temporary is rejected.
template <std::ranges::forward_range Range, typename Value, typename Projection = std::identity>
    requires std::ranges::borrowed_range<Range>
[[nodiscard]] auto* find_ptr(Range&& range, const Value& value, Projection projection = {}) {
    const auto found = std::ranges::find(range, value, std::move(projection));
    return found == std::ranges::end(range) ? nullptr : std::addressof(*found);
}

/// The value `map` holds for `key`, or null: for a map, that is anything whose `find` gives an
/// iterator to a pair. `map` has to outlive the pointer, so a temporary is rejected.
template <typename Map, typename Key>
    requires std::is_lvalue_reference_v<Map>
[[nodiscard]] auto* find_mapped(Map&& map, const Key& key) {
    const auto found = map.find(key);
    return found == map.end() ? nullptr : std::addressof(found->second);
}

} // namespace lunebar::core
