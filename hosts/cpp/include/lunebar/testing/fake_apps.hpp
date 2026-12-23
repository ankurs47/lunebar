#pragma once

#include "lunebar/core/apps.hpp"
#include "lunebar/core/error.hpp"

#include <algorithm>
#include <atomic>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace lunebar::testing {

/// A `core::AppSource` with the apps a test gives it; `reads()` counts how often it was read.
class FakeAppSource final : public core::AppSource {
public:
    void set(std::vector<core::AppEntry> entries) {
        const std::scoped_lock lock(mutex_);
        entries_ = std::move(entries);
    }
    [[nodiscard]] int reads() const { return reads_.load(); }

    /// Makes reads fail until `succeed`.
    void fail(core::Error error) {
        const std::scoped_lock lock(mutex_);
        failure_ = std::move(error);
    }
    void succeed() {
        const std::scoped_lock lock(mutex_);
        failure_.reset();
    }

    /// Runs on the worker of each read once it has decided whether to fail, and before it
    /// answers: a test holds a read open here. Set before the first read.
    std::move_only_function<void()> while_reading;

    [[nodiscard]] std::vector<core::AppEntry> read() override {
        reads_.fetch_add(1);
        std::optional<core::Error> failure;
        std::vector<core::AppEntry> entries;
        {
            const std::scoped_lock lock(mutex_);
            failure = failure_;
            entries = entries_;
        }
        if (while_reading) {
            while_reading();
        }
        if (failure) {
            throw *failure;
        }
        return entries;
    }

private:
    std::mutex mutex_;
    std::vector<core::AppEntry> entries_;
    std::optional<core::Error> failure_;
    std::atomic<int> reads_ = 0;
};

/// A `core::AppLauncher` that records what it was asked to start, and knows only `known`.
class FakeAppLauncher final : public core::AppLauncher {
public:
    std::vector<std::string> known;
    std::vector<std::string> launched; // "id" or "id#action"

    void launch(std::string_view id, std::optional<std::string_view> action) override {
        if (!std::ranges::contains(known, id)) {
            throw core::Error::failed("no app '" + std::string(id) + "'");
        }
        launched.push_back(std::string(id) + (action ? "#" + std::string(*action) : ""));
    }
};

} // namespace lunebar::testing
