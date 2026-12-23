#pragma once

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/contract/value.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace lunebar::services {

class Subscription;

/// What a service last published, and the runtimes subscribed to its changes: one per service and
/// process, so a runtime opened after a reload starts from the same values. Each snapshot's changes
/// go to every subscriber as one update, `{ lists, values }`: a change per changed list
/// (`{ field, add, update, remove, order }`), and the changed plain and item fields by name. JS
/// applies the lists first, so an item field naming an item added in the same snapshot finds it.
class Published : public std::enable_shared_from_this<Published> {
public:
    using Subscriber = std::function<void(const contract::Value&)>;

    /// `values` has one value per field of `table`, in order: neutral ones, until the first
    /// `publish`.
    [[nodiscard]] static std::shared_ptr<Published>
    make(const contract::services::ServiceTable& table, std::vector<contract::Value> values);
    /// As `make`, with `values` already a snapshot.
    [[nodiscard]] static std::shared_ptr<Published>
    make_ready(const contract::services::ServiceTable& table, std::vector<contract::Value> values);

    Published(const Published&) = delete;
    Published& operator=(const Published&) = delete;

    [[nodiscard]] const contract::services::ServiceTable& table() const noexcept { return *table_; }
    /// Whether a snapshot was published: until then the values are neutral, and JS holds the
    /// fields pending.
    [[nodiscard]] bool is_ready() const noexcept { return ready_; }
    /// Every field's current value, by name.
    [[nodiscard]] contract::Value values() const;

    /// Takes `values` as current and sends each subscriber what changed. The first is always
    /// sent, empty if nothing changed, since it ends the fields' pending.
    void publish(std::vector<contract::Value> values);
    /// As `publish`, except that before the first snapshot it only replaces the neutral values, so
    /// the fields stay pending: for what an option changes before the backend has answered.
    void refresh(std::vector<contract::Value> values);

    /// Calls `subscriber(update)` with each snapshot's changes until the subscription is dropped.
    [[nodiscard]] Subscription subscribe(Subscriber subscriber);
    [[nodiscard]] std::size_t subscriber_count() const noexcept { return subscribers_.size(); }

private:
    friend class Subscription;

    Published(const contract::services::ServiceTable& table, std::vector<contract::Value> values,
              bool ready);

    void unsubscribe(std::uint64_t id) noexcept;

    const contract::services::ServiceTable* table_;
    /// One value per field, in the table's order.
    std::vector<contract::Value> current_;
    /// Shared, so a subscriber that unsubscribes while it handles an update stays alive.
    std::vector<std::pair<std::uint64_t, std::shared_ptr<Subscriber>>> subscribers_;
    std::uint64_t next_id_ = 0;
    bool ready_;
    /// Whether `refresh` replaced values before the first snapshot. A runtime may have read any of
    /// them in between, so that snapshot sends every field instead of what changed.
    bool refreshed_ = false;
};

/// A runtime's subscription; dropping it (freeing its handle) unsubscribes.
class Subscription {
public:
    Subscription() = default;
    ~Subscription();

    Subscription(const Subscription&) = delete;
    Subscription& operator=(const Subscription&) = delete;
    Subscription(Subscription&& other) noexcept;
    Subscription& operator=(Subscription&& other) noexcept;

private:
    friend class Published;
    Subscription(std::weak_ptr<Published> published, std::uint64_t id) noexcept
        : published_(std::move(published)), id_(id) {}

    void reset() noexcept;

    std::weak_ptr<Published> published_;
    std::uint64_t id_ = 0;
};

} // namespace lunebar::services
