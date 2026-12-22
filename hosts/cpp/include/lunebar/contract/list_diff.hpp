#pragma once

#include "lunebar/contract/value.hpp"

#include <optional>
#include <span>

namespace lunebar::contract {

/// Equal at any depth, with a whole float equal to the same integer (JS sends 50 as 50.0).
[[nodiscard]] bool same_value(const Value& a, const Value& b);

/// The change of a list field of items (objects matched by `id`), as the JS wrapper applies it:
/// `{ add, update, remove, order }`, or `nullopt` when `old_items` and `new_items` are the same.
/// `add` has whole items, `update` an item's `id` and its changed fields, `remove` ids, and
/// `order` the ids in their new order, or null when order and membership stayed.
/// The first of equal ids wins.
[[nodiscard]] std::optional<Value> diff_list(std::span<const Value> old_items,
                                             std::span<const Value> new_items);

} // namespace lunebar::contract
