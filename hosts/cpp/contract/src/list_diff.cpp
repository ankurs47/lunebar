#include "lunebar/contract/list_diff.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>

namespace lunebar::contract {

namespace {

/// Lists at most this long are searched in order; a map costs more than it saves.
constexpr std::size_t index_above = 8;

/// An `id` that can key a map: ids are strings or whole numbers.
using Key = std::variant<std::string_view, std::int64_t>;

std::optional<Key> key_of(const Value& id) {
    if (const auto* text = std::get_if<std::string>(&id.data)) {
        return Key{std::string_view(*text)};
    }
    if (const auto* number = std::get_if<std::int64_t>(&id.data)) {
        return Key{*number};
    }
    // A whole float is the same id as the integer (`same_value`: 7 equals 7.0).
    if (const auto* real = std::get_if<double>(&id.data);
        real != nullptr && std::trunc(*real) == *real && *real >= -0x1p63 && *real < 0x1p63) {
        return Key{static_cast<std::int64_t>(*real)};
    }
    return std::nullopt;
}

const Value& id_of(const Value& item) {
    return item.get("id");
}

/// A list's items by `id`: searched in order when short or when some id is neither a string nor a
/// whole number, from a map otherwise. The first of equal ids wins either way.
class Items {
public:
    explicit Items(std::span<const Value> list) : list_(list) {
        if (list.size() > index_above) {
            index_ = build_index(list);
        }
    }

    [[nodiscard]] const Value* find(const Value& id) const {
        if (!index_) {
            const auto it = std::ranges::find_if(
                list_, [&id](const Value& item) { return same_value(id_of(item), id); });
            return it == list_.end() ? nullptr : &*it;
        }
        const auto key = key_of(id);
        const auto it = key ? index_->find(*key) : index_->end();
        return it == index_->end() ? nullptr : it->second;
    }

private:
    using Index = std::unordered_map<Key, const Value*>;

    static std::optional<Index> build_index(std::span<const Value> list) {
        Index index;
        index.reserve(list.size());
        for (const Value& item : list) {
            const auto key = key_of(id_of(item));
            if (!key) {
                return std::nullopt;
            }
            index.emplace(*key, &item);
        }
        return index;
    }

    std::span<const Value> list_;
    std::optional<Index> index_;
};

/// `{ id, field: value, ... }` with the fields of `after` that differ from `before`.
std::optional<Value> changed_fields(const Value& before, const Value& after) {
    const ValueObject* fields = after.as_object();
    if (fields == nullptr) {
        return std::nullopt;
    }
    // The usual case: the same keys in the same order, so no lookups.
    const ValueObject* was = before.as_object();
    const auto same_key = [](const auto& a, const auto& b) { return a.first == b.first; };
    const bool aligned = was != nullptr && std::ranges::equal(*was, *fields, same_key);

    ValueObject changed;
    for (std::size_t i = 0; i < fields->size(); ++i) {
        const auto& [key, value] = (*fields)[i];
        if (key == "id") {
            continue;
        }
        const Value& previous = aligned ? (*was)[i].second : before.get(key);
        if (!same_value(previous, value)) {
            changed.emplace_back(key, value);
        }
    }
    if (changed.empty()) {
        return std::nullopt;
    }
    changed.insert(changed.begin(), {"id", id_of(after)});
    return Value::object(std::move(changed));
}

} // namespace

bool same_value(const Value& a, const Value& b) {
    const auto whole_float_equal = [](const Value& integer, const Value& real) {
        const auto* i = std::get_if<std::int64_t>(&integer.data);
        const auto* f = std::get_if<double>(&real.data);
        return i != nullptr && f != nullptr && static_cast<double>(*i) == *f;
    };
    if (whole_float_equal(a, b) || whole_float_equal(b, a)) {
        return true;
    }
    if (const auto *x = a.as_array(), *y = b.as_array(); x != nullptr && y != nullptr) {
        return std::ranges::equal(*x, *y, same_value);
    }
    if (const auto *x = a.as_object(), *y = b.as_object(); x != nullptr && y != nullptr) {
        return std::ranges::equal(*x, *y, [](const auto& p, const auto& q) {
            return p.first == q.first && same_value(p.second, q.second);
        });
    }
    return a == b;
}

std::optional<Value> diff_list(std::span<const Value> old_items, std::span<const Value> new_items) {
    const Items in_old(old_items);
    const Items in_new(new_items);

    ValueArray add;
    ValueArray update;
    for (const Value& item : new_items) {
        if (const Value* before = in_old.find(id_of(item))) {
            if (auto change = changed_fields(*before, item)) {
                update.push_back(std::move(*change));
            }
        } else {
            add.push_back(item);
        }
    }

    ValueArray remove;
    for (const Value& item : old_items) {
        if (in_new.find(id_of(item)) == nullptr) {
            remove.push_back(id_of(item));
        }
    }

    const bool reordered = new_items.size() != old_items.size() ||
                           !std::ranges::equal(new_items, old_items, same_value, id_of, id_of);
    if (add.empty() && update.empty() && !reordered) {
        return std::nullopt;
    }

    ValueArray ids;
    if (reordered) {
        ids.reserve(new_items.size());
        std::ranges::transform(new_items, std::back_inserter(ids), id_of);
    }
    return Value::object({
        {"add", Value::array(std::move(add))},
        {"update", Value::array(std::move(update))},
        {"remove", Value::array(std::move(remove))},
        {"order", reordered ? Value::array(std::move(ids)) : Value(nullptr)},
    });
}

} // namespace lunebar::contract
