#pragma once

#include <expected>
#include <optional>
#include <utility>
#include <vector>

namespace lunebar::core {

/// Where a program that reloads its configuration in a second instance is: no instance while it
/// starts, then the active one, then the active one and the pending one a reload is trying. The
/// transitions live here, with no I/O, so what may follow what is tested on its own.
template <typename Instance> class ReloadState {
public:
    [[nodiscard]] const Instance* active() const noexcept { return value_or_null(active_); }
    [[nodiscard]] const Instance* pending() const noexcept { return value_or_null(pending_); }
    [[nodiscard]] bool is_reloading() const noexcept { return pending_.has_value(); }

    /// The first instance starts. Not from any other state: the instance there is is kept, and
    /// `instance` is handed back.
    [[nodiscard]] std::expected<void, Instance> start(Instance instance) {
        if (active_) {
            return std::unexpected(std::move(instance));
        }
        active_ = std::move(instance);
        return {};
    }

    /// A reload's instance starts. Yields the pending one it replaces, if a reload was already
    /// running, to be shut down. Before the first instance there is no reload to run, and
    /// `instance` is handed back.
    [[nodiscard]] std::expected<std::optional<Instance>, Instance> reload(Instance instance) {
        if (!active_) {
            return std::unexpected(std::move(instance));
        }
        return std::exchange(pending_, std::move(instance));
    }

    /// The pending instance loaded and is the active one now: yields `{new, old}`.
    [[nodiscard]] std::optional<std::pair<Instance, Instance>> accept() {
        if (!pending_) {
            return std::nullopt;
        }
        auto old = std::exchange(active_, std::exchange(pending_, std::nullopt));
        return std::pair{*active_, std::move(*old)};
    }

    /// The pending instance failed and the active one stays: yields the failed one.
    [[nodiscard]] std::optional<Instance> reject() { return std::exchange(pending_, std::nullopt); }

    /// Every instance, pending first, leaving none: the program is quitting.
    [[nodiscard]] std::vector<Instance> take_all() {
        std::vector<Instance> all;
        if (pending_) {
            all.push_back(std::move(*pending_));
        }
        if (active_) {
            all.push_back(std::move(*active_));
        }
        pending_.reset();
        active_.reset();
        return all;
    }

private:
    static const Instance* value_or_null(const std::optional<Instance>& slot) noexcept {
        return slot ? &*slot : nullptr;
    }

    std::optional<Instance> active_;
    std::optional<Instance> pending_;
};

} // namespace lunebar::core
