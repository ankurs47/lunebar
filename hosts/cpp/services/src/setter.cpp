#include "lunebar/services/setter.hpp"

#include "lunebar/core/log.hpp"

#include <algorithm>
#include <ranges>

namespace lunebar::services {

using contract::Value;

Write nothing_sent() {
    co_return;
}

bool same(const Value& a, const Value& b) {
    const auto* const x = a.as_array();
    const auto* const y = b.as_array();
    if (x != nullptr && y != nullptr) {
        return std::ranges::equal(*x, *y, same);
    }
    const auto* const left = a.as_object();
    const auto* const right = b.as_object();
    if (left != nullptr && right != nullptr) {
        return std::ranges::equal(*left, *right, [](const auto& p, const auto& q) {
            return p.first == q.first && same(p.second, q.second);
        });
    }
    const auto number_a = a.as_f64();
    const auto number_b = b.as_f64();
    if (number_a && number_b) {
        return *number_a == *number_b;
    }
    return a == b;
}

std::shared_ptr<Setter> Setter::make(std::string target, Send send) {
    return std::shared_ptr<Setter>(new Setter(std::move(target), std::move(send)));
}

void Setter::write(const std::string& key, Value value, const Value& current) {
    if (const auto slot = slots_.find(key); slot != slots_.end()) {
        // Back to the value in flight: nothing need follow it.
        slot->second.waiting =
            same(slot->second.in_flight, value) ? std::nullopt : std::optional(std::move(value));
        return;
    }
    if (same(current, value)) {
        return;
    }
    slots_.emplace(key, Slot{.in_flight = value, .waiting = std::nullopt});
    send_now(key, value);
}

// Outside any borrow of the slots: a sender may build its task from the setter's own state.
void Setter::send_now(const std::string& key, const Value& value) {
    tasks_.spawn(run, weak_from_this(), target_, key, send_(key, value));
}

core::Task<void> Setter::run(std::stop_token /*stop*/, std::weak_ptr<Setter> weak,
                             std::string target, std::string key, Write sent) {
    try {
        co_await std::move(sent);
    } catch (const core::Error& error) {
        core::log_warn(target, "writing {} failed: {}", key, error.what());
    }
    if (const auto self = weak.lock()) {
        self->answered(key);
    }
}

void Setter::send_logged(std::string what, Write write) {
    tasks_.spawn(log_failure, target_, std::move(what), std::move(write));
}

core::Task<void> Setter::log_failure(std::stop_token /*stop*/, std::string target,
                                     std::string what, Write sent) {
    try {
        co_await std::move(sent);
    } catch (const core::Error& error) {
        core::log_warn(target, "{} failed: {}", what, error.what());
    }
}

// Sends the value that waited, if any; otherwise the key is idle again.
void Setter::answered(const std::string& key) {
    const auto slot = slots_.find(key);
    if (slot == slots_.end()) {
        return;
    }
    if (!slot->second.waiting) {
        slots_.erase(slot);
        return;
    }
    auto next = *std::exchange(slot->second.waiting, std::nullopt);
    slot->second.in_flight = next;
    send_now(key, next);
}

} // namespace lunebar::services
