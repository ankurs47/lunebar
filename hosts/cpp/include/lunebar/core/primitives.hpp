#pragma once

#include "lunebar/core/error.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace lunebar::core {

/// Coroutines wait (with mandatory timeout + stop_token) until a backend signals ready or failed.
class ReadyGate {
public:
    ReadyGate();
    ~ReadyGate();

    ReadyGate(const ReadyGate&) = delete;
    ReadyGate& operator=(const ReadyGate&) = delete;

    void mark_ready();
    void mark_failed(const Error& err);
    void reset();

    [[nodiscard]] bool is_ready() const noexcept;
    [[nodiscard]] std::size_t waiter_count() const noexcept;
    [[nodiscard]] Task<void> wait(Scheduler& scheduler, std::chrono::milliseconds timeout,
                                  std::stop_token stop);

private:
    struct Waiter {
        Scheduler* scheduler = nullptr;
        TimerId timer_id = 0;
        std::coroutine_handle<> continuation;
        std::optional<Error> error;
        bool succeeded = false;
        bool done = false;
        bool destroyed = false;
    };

    struct State {
        enum class Status : std::uint8_t { Pending, Ready, Failed };
        Status status = Status::Pending;
        std::optional<Error> failure;
        std::vector<std::shared_ptr<Waiter>> waiters;
    };

    std::shared_ptr<State> state_;
};

/// Exponential reconnect / surface-recreate backoff policy.
class Backoff {
public:
    Backoff(std::chrono::milliseconds initial, std::chrono::milliseconds max_delay) noexcept;

    [[nodiscard]] std::chrono::milliseconds next() noexcept;
    void reset() noexcept;
    [[nodiscard]] std::chrono::milliseconds current() const noexcept { return current_; }

private:
    std::chrono::milliseconds initial_;
    std::chrono::milliseconds max_;
    std::chrono::milliseconds current_;
};

/// Move-aware diff of keyed lists by `id` (indexed with a hash map past 8 items).
template <typename Item> struct ListDiffResult {
    std::vector<Item> added;
    std::vector<Item> updated;
    std::vector<std::string> removed;
    std::vector<std::string> order;
};

template <typename Item, typename IdFn, typename EqFn = std::equal_to<Item>>
[[nodiscard]] ListDiffResult<Item> diff_keyed_list(const std::vector<Item>& previous,
                                                   std::vector<Item> next, IdFn&& id_of,
                                                   EqFn&& equal = {}) {
    ListDiffResult<Item> diff;
    diff.order.reserve(next.size());

    constexpr std::size_t kIndexThreshold = 8;
    const bool use_index = previous.size() > kIndexThreshold;

    std::unordered_map<std::string_view, std::size_t> prev_index;
    if (use_index) {
        prev_index.reserve(previous.size());
        for (std::size_t i = 0; i < previous.size(); ++i) {
            prev_index.emplace(std::string_view(id_of(previous[i])), i);
        }
    }

    std::vector<bool> seen(previous.size(), false);
    for (auto& item : next) {
        std::string_view key(id_of(item));
        diff.order.emplace_back(key);

        std::optional<std::size_t> match;
        if (use_index) {
            if (auto it = prev_index.find(key); it != prev_index.end()) {
                match = it->second;
            }
        } else {
            for (std::size_t i = 0; i < previous.size(); ++i) {
                if (!seen[i] && std::string_view(id_of(previous[i])) == key) {
                    match = i;
                    break;
                }
            }
        }

        if (!match.has_value()) {
            diff.added.push_back(std::move(item));
        } else {
            seen[*match] = true;
            if (!equal(previous[*match], item)) {
                diff.updated.push_back(std::move(item));
            }
        }
    }

    for (std::size_t i = 0; i < previous.size(); ++i) {
        if (!seen[i]) {
            diff.removed.emplace_back(id_of(previous[i]));
        }
    }

    return diff;
}

} // namespace lunebar::core
