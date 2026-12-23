#pragma once

// Keeps a backend's lists up to date from an event stream plus snapshots: events that can't be
// applied in place fetch a new snapshot. One fetch runs at a time; an event during it fetches once
// more after it, so the last snapshot is never older than the last event. Hyprland and Sway share
// it; each supplies how to fetch, set and publish a snapshot.

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"

#include <functional>
#include <optional>
#include <stop_token>
#include <string>

namespace lunebar::services::compositor {

template <typename Snapshot> class Refetcher {
public:
    /// What a backend gives the loop. The functions may use the backend, which owns the
    /// refetcher: they are not called after it is gone.
    struct Hooks {
        /// The backend's name, for logs.
        std::string backend;
        /// Fetches a snapshot; throws `core::Error` with the reason.
        std::move_only_function<core::Task<Snapshot>(std::stop_token)> fetch;
        /// Makes `snapshot` the state the in-place events apply to.
        std::move_only_function<void(Snapshot)> set;
        /// Puts the state in the lists.
        std::move_only_function<void()> publish;
    };

    Refetcher(core::Scheduler& scheduler, Hooks hooks)
        : scheduler_(scheduler), hooks_(std::move(hooks)) {}

    Refetcher(const Refetcher&) = delete;
    Refetcher& operator=(const Refetcher&) = delete;

    /// Fetches and publishes the first snapshot, then whatever events made stale meanwhile.
    [[nodiscard]] core::Task<void> first_snapshot(std::stop_token stop) {
        std::optional<Snapshot> first;
        try {
            first = co_await hooks_.fetch(stop);
        } catch (...) {
            fetching_ = false;
            throw;
        }
        fetching_ = false;
        hooks_.set(std::move(*first));
        hooks_.publish();
        if (std::exchange(stale_, false)) {
            refresh();
        }
    }

    /// After a batch of events: `changed` if some applied in place, `needs_snapshot` if some can
    /// only be shown by a new snapshot. A fetch already running began before these events, so it
    /// doesn't show them: either kind makes it stale.
    void events_applied(bool changed, bool needs_snapshot) {
        if (changed) {
            hooks_.publish();
        }
        if (needs_snapshot || (changed && fetching_)) {
            refresh();
        }
    }

    /// Fetches a snapshot, or another after the one running.
    void refresh() {
        if (std::exchange(fetching_, true)) {
            stale_ = true;
            return;
        }
        loop_.spawn([](std::stop_token stop,
                       Refetcher* self) -> core::Task<void> { co_await self->refetch(stop); },
                    this);
    }

private:
    // Fetches until no event came during the last fetch, failed or not. A failure with no event
    // since waits for the next one, so a compositor that keeps failing isn't asked in a loop.
    core::Task<void> refetch(std::stop_token stop) {
        for (;;) {
            stale_ = false;
            std::optional<Snapshot> snapshot;
            std::string failure;
            try {
                snapshot = co_await hooks_.fetch(stop);
            } catch (const core::Error& error) {
                if (error.kind() == core::ErrorKind::Cancelled) {
                    throw;
                }
                failure = error.what();
            }
            if (snapshot) {
                hooks_.set(std::move(*snapshot));
                hooks_.publish();
            } else {
                core::log_warn("compositor", "{}: {}", hooks_.backend, failure);
            }
            if (!stale_) {
                fetching_ = false;
                co_return;
            }
        }
    }

    core::Scheduler& scheduler_;
    Hooks hooks_;
    // Until the first snapshot a fetch is due, so events before it only make it stale.
    bool fetching_ = true;
    bool stale_ = false;
    core::TaskScope loop_;
};

} // namespace lunebar::services::compositor
