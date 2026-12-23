#pragma once

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/contract/value.hpp"
#include "lunebar/core/scheduler.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/services/feeds.hpp"
#include "lunebar/services/options.hpp"
#include "lunebar/services/published.hpp"
#include "lunebar/services/setter.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace lunebar::services {

/// A backend's one listener: told after each change of its snapshot. A listener set during a
/// notification takes effect from the next.
class Notifier {
public:
    void listen(std::function<void()> on_change) {
        listener_ = std::make_shared<std::function<void()>>(std::move(on_change));
    }
    void notify() const {
        if (const auto listener = listener_; listener && *listener) {
            (*listener)();
        }
    }

private:
    std::shared_ptr<std::function<void()>> listener_;
};

/// What a service reads its state from (a daemon, /proc, a fake): a snapshot, the feeds it is
/// followed for, and a change callback. `Follow` compares by value so a repeat is not a change.
template <typename Snapshot, typename Follow = std::monostate> class Source {
public:
    virtual ~Source() = default;

    virtual void listen(std::function<void()> on_change) = 0;
    virtual void follow(const Follow& /*follow*/) {}
    [[nodiscard]] virtual Snapshot snapshot() const = 0;
};

/// A source for tests: the test sets the snapshot and reads back what is followed and asked.
/// `Base` is `Source<Snapshot, Follow>` or an interface that extends it.
template <typename Base, typename Snapshot, typename Follow = std::monostate,
          typename Request = std::monostate>
class FakeSource : public Base {
public:
    void set(Snapshot snapshot) {
        snapshot_ = std::move(snapshot);
        notifier_.notify();
    }
    /// Changes the snapshot in place; returns what `change` returns.
    template <typename Change> auto update(Change&& change) {
        struct Notify {
            const Notifier& notifier;
            ~Notify() { notifier.notify(); }
        } const notify{notifier_};
        return std::forward<Change>(change)(snapshot_);
    }
    /// A snapshot the next `follow` publishes, once.
    void set_on_follow(Snapshot snapshot) { on_follow_ = std::move(snapshot); }

    [[nodiscard]] const Follow& following() const noexcept { return follow_; }
    void record(Request request) { requests_.push_back(std::move(request)); }
    [[nodiscard]] std::vector<Request> take_requests() { return std::exchange(requests_, {}); }

    void listen(std::function<void()> on_change) override {
        notifier_.listen(std::move(on_change));
    }
    void follow(const Follow& follow) override {
        follow_ = follow;
        if (on_follow_) {
            set(*std::exchange(on_follow_, std::nullopt));
        }
    }
    [[nodiscard]] Snapshot snapshot() const override { return snapshot_; }

private:
    Snapshot snapshot_{};
    Follow follow_{};
    std::optional<Snapshot> on_follow_;
    std::vector<Request> requests_;
    Notifier notifier_;
};

/// The core of a service with a backend: follows its feeds on the backend, and republishes the
/// backend's snapshot after each change. Swapping the backend stops the old one.
template <typename Snapshot, typename Follow>
class Backed : public std::enable_shared_from_this<Backed<Snapshot, Follow>> {
public:
    using Backend = Source<Snapshot, Follow>;
    /// What to follow while the feeds run.
    using FollowOf = std::function<Follow(const Feeds&)>;
    /// The table's values for a snapshot, in the table's order.
    using Values = std::function<std::vector<contract::Value>(const Snapshot&)>;

    [[nodiscard]] static std::shared_ptr<Backed> make(core::Scheduler& scheduler,
                                                      const contract::services::ServiceTable& table,
                                                      std::shared_ptr<Backend> backend,
                                                      FollowOf follow_of, Values values) {
        auto initial = values(Snapshot{});
        const std::shared_ptr<Backed> backed(new Backed(
            Published::make(table, std::move(initial)), Feeds::for_table(scheduler, table),
            std::move(backend), std::move(follow_of), std::move(values)));
        const std::weak_ptr<Backed> weak = backed;
        backed->feeds_->listen([weak](std::string_view, bool) {
            if (const auto self = weak.lock()) {
                self->follow();
            }
        });
        // Not published: the fields stay pending until the backend's first change.
        backed->attach();
        return backed;
    }

    /// Swaps the backend and publishes its snapshot: tests fake the daemon with it.
    void use_backend(std::shared_ptr<Backend> backend) {
        const auto old = std::exchange(backend_, std::move(backend));
        old->follow(Follow{});
        old->listen([] {});
        attach();
        republish();
    }

    [[nodiscard]] std::shared_ptr<Backend> backend() const { return backend_; }
    [[nodiscard]] const std::shared_ptr<Published>& published() const noexcept {
        return published_;
    }
    [[nodiscard]] const std::shared_ptr<Feeds>& feeds() const noexcept { return feeds_; }

    /// An async method's result: `outcome` once it is done, as the service's `action` failing or
    /// null. The feed is held for the call's whole life (a pairing or join waits up to a minute),
    /// then lingers as after any reader; a cancelled call drops the lease with the coroutine. The
    /// lease and the service's name are taken here, not in the coroutine, which outlives `this`.
    [[nodiscard]] core::Task<contract::Value> run_async(std::string action, std::string feed,
                                                        Write outcome) {
        return run_held(feeds_->acquire(feed), std::string(published_->table().name),
                        std::move(action), std::move(outcome));
    }

    void republish() {
        published_->publish(values_(backend_->snapshot()));
        if (after_update_) {
            after_update_();
        }
    }
    /// As `republish`, but the fields stay pending until the backend's first snapshot: for an
    /// option that changes what the table publishes.
    void refresh() {
        published_->refresh(values_(backend_->snapshot()));
        if (after_update_) {
            after_update_();
        }
    }
    /// Calls `after` after each republish: for a service whose values change with time as well.
    void after_update(std::function<void()> after) { after_update_ = std::move(after); }

private:
    static core::Task<contract::Value> run_held(std::optional<Lease> lease, std::string service,
                                                std::string action, Write outcome) {
        const auto held = std::move(lease);
        try {
            co_await std::move(outcome);
        } catch (const core::Error& error) {
            throw action_failed(service, action, error.what());
        }
        co_return contract::Value();
    }

    Backed(std::shared_ptr<Published> published, std::shared_ptr<Feeds> feeds,
           std::shared_ptr<Backend> backend, FollowOf follow_of, Values values)
        : published_(std::move(published)), feeds_(std::move(feeds)), backend_(std::move(backend)),
          follow_of_(std::move(follow_of)), values_(std::move(values)) {}

    void attach() {
        const std::weak_ptr<Backed> weak = this->shared_from_this();
        backend_->listen([weak] {
            if (const auto self = weak.lock()) {
                self->republish();
            }
        });
        follow();
    }
    void follow() { backend_->follow(follow_of_(*feeds_)); }

    std::shared_ptr<Published> published_;
    std::shared_ptr<Feeds> feeds_;
    std::shared_ptr<Backend> backend_;
    FollowOf follow_of_;
    Values values_;
    std::function<void()> after_update_;
};

} // namespace lunebar::services
