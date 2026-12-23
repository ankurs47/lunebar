#include "lunebar/services/published.hpp"

#include "lunebar/contract/list_diff.hpp"
#include "lunebar/core/assert.hpp"

#include <algorithm>
#include <optional>
#include <ranges>

namespace lunebar::services {

using contract::Value;
using contract::ValueArray;
using contract::ValueObject;
using contract::services::FieldKind;

namespace {

// One delivery that turns `old_values` into `new_values`, so JS applies a snapshot at once. Null
// when nothing changed; with `all`, every plain and item field counts as changed.
std::optional<Value> update(const contract::services::ServiceTable& table,
                            const std::vector<Value>& old_values,
                            const std::vector<Value>& new_values, bool all) {
    ValueArray lists;
    ValueObject values;
    for (const auto& [field, before, after] :
         std::views::zip(table.fields, old_values, new_values)) {
        if (field.kind == FieldKind::Constant) {
            continue;
        }
        const auto* const old_items = before.as_array();
        const auto* const new_items = after.as_array();
        if (field.kind == FieldKind::List && old_items != nullptr && new_items != nullptr) {
            if (auto change = contract::diff_list(*old_items, *new_items)) {
                ValueObject entries{{"field", Value(field.name)}};
                const auto* const diff = change->as_object();
                entries.insert(entries.end(), diff->begin(), diff->end());
                lists.emplace_back(Value::object(std::move(entries)));
            }
        } else if (all || !contract::same_value(before, after)) {
            values.emplace_back(std::string(field.name), after);
        }
    }
    if (lists.empty() && values.empty()) {
        return std::nullopt;
    }
    return Value::object(
        {{"lists", Value::array(std::move(lists))}, {"values", Value::object(std::move(values))}});
}

Value empty_update() {
    return Value::object({{"lists", Value::array()}, {"values", Value::object()}});
}

// A service's values function and its table list the same fields; a short one would silently drop
// the rest in the diff.
void check_length(const contract::services::ServiceTable& table, const std::vector<Value>& values) {
    LUNEBAR_PRE(values.size() == table.fields.size(), "a service's values don't match its table");
}

} // namespace

Published::Published(const contract::services::ServiceTable& table, std::vector<Value> values,
                     bool ready)
    : table_(&table), current_(std::move(values)), ready_(ready) {
    check_length(table, current_);
}

std::shared_ptr<Published> Published::make(const contract::services::ServiceTable& table,
                                           std::vector<Value> values) {
    return std::shared_ptr<Published>(new Published(table, std::move(values), false));
}

std::shared_ptr<Published> Published::make_ready(const contract::services::ServiceTable& table,
                                                 std::vector<Value> values) {
    return std::shared_ptr<Published>(new Published(table, std::move(values), true));
}

Value Published::values() const {
    ValueObject fields;
    for (const auto& [field, value] : std::views::zip(table_->fields, current_)) {
        fields.emplace_back(std::string(field.name), value);
    }
    return Value::object(std::move(fields));
}

void Published::publish(std::vector<Value> values) {
    check_length(*table_, values);
    const bool first = !std::exchange(ready_, true);
    const auto old_values = std::exchange(current_, std::move(values));
    const bool all = first && std::exchange(refreshed_, false);
    auto changed = update(*table_, old_values, current_, all);
    if (!changed && first) {
        changed = empty_update();
    }
    if (!changed) {
        return;
    }
    // Called outside the list: a subscriber's runtime may unsubscribe, itself or another, while it
    // handles one. One that is gone by its turn is not called, and one running stays alive.
    std::vector<std::weak_ptr<Subscriber>> receivers;
    receivers.reserve(subscribers_.size());
    for (const auto& [id, subscriber] : subscribers_) {
        receivers.push_back(subscriber);
    }
    for (const auto& receiver : receivers) {
        if (const auto subscriber = receiver.lock()) {
            (*subscriber)(*changed);
        }
    }
}

void Published::refresh(std::vector<Value> values) {
    check_length(*table_, values);
    if (ready_) {
        publish(std::move(values));
        return;
    }
    current_ = std::move(values);
    refreshed_ = true;
}

Subscription Published::subscribe(Subscriber subscriber) {
    const auto id = ++next_id_;
    subscribers_.emplace_back(id, std::make_shared<Subscriber>(std::move(subscriber)));
    return {weak_from_this(), id};
}

void Published::unsubscribe(std::uint64_t id) noexcept {
    std::erase_if(subscribers_, [id](const auto& entry) { return entry.first == id; });
}

Subscription::~Subscription() {
    reset();
}

Subscription::Subscription(Subscription&& other) noexcept
    : published_(std::move(other.published_)), id_(std::exchange(other.id_, 0)) {
}

Subscription& Subscription::operator=(Subscription&& other) noexcept {
    if (this != &other) {
        reset();
        published_ = std::move(other.published_);
        id_ = std::exchange(other.id_, 0);
    }
    return *this;
}

void Subscription::reset() noexcept {
    if (const auto published = published_.lock(); published && id_ != 0) {
        published->unsubscribe(id_);
    }
    published_.reset();
    id_ = 0;
}

} // namespace lunebar::services
