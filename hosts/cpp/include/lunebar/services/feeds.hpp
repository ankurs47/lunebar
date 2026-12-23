#pragma once

#include "lunebar/contract/generated/service_tables.hpp"
#include "lunebar/core/scheduler.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace lunebar::services {

class Lease;

/// A service's feeds: each runs while anything holds a lease on it, and for a linger period after
/// the last lease goes, so a reopened dropdown does not restart its work. The service hears each
/// start and stop through its listener.
class Feeds : public std::enable_shared_from_this<Feeds> {
public:
    /// How long a feed runs on after its last reader, unless the service's options say otherwise.
    static constexpr std::chrono::milliseconds kDefaultLinger{10'000};
    /// How long a touch runs a feed at least: the time a write may take to be confirmed.
    static constexpr std::chrono::milliseconds kMinTouch{5'000};

    using Listener = std::function<void(std::string_view feed, bool running)>;

    enum class State : std::uint8_t { Stopped, Lingering, Running };

    struct Description {
        std::string_view name;
        State state;
        std::size_t leases;
    };

    [[nodiscard]] static std::shared_ptr<Feeds> make(core::Scheduler& scheduler,
                                                     const std::vector<std::string_view>& names);
    /// The feeds the table's fields name, in order of first use.
    [[nodiscard]] static std::shared_ptr<Feeds>
    for_table(core::Scheduler& scheduler, const contract::services::ServiceTable& table);
    ~Feeds();

    Feeds(const Feeds&) = delete;
    Feeds& operator=(const Feeds&) = delete;

    /// `listener(feed, running)` on each start and stop.
    void listen(Listener listener) { listener_ = std::make_shared<Listener>(std::move(listener)); }
    void set_linger(std::chrono::milliseconds linger) noexcept { linger_ = linger; }

    /// Each feed's name, state and leases, for `lunebar msg services`.
    [[nodiscard]] std::vector<Description> describe() const;
    [[nodiscard]] bool running(std::string_view name) const;

    /// Starts `name` if it is not running and holds it until the lease is dropped; none for a feed
    /// the service does not have.
    [[nodiscard]] std::optional<Lease> acquire(std::string_view name);

    /// Runs `name` for one linger period, or keeps it running that long after its last lease: a
    /// read with no subscriber, a write. At least `kMinTouch`, so a write's confirmation arrives
    /// even with a linger of 0.
    void touch(std::string_view name);

private:
    friend class Lease;

    struct Feed {
        std::string_view name;
        std::size_t leases = 0;
        bool running = false;
        core::ScopedTimer linger;
        /// Until when the last touch keeps it running, whatever leases come and go meanwhile.
        std::optional<core::Clock::time_point> touched_until;
    };

    Feeds(core::Scheduler& scheduler, const std::vector<std::string_view>& names);

    [[nodiscard]] Feed* find(std::string_view name);
    void release(std::size_t index);
    void start(std::size_t index);
    void stop(std::size_t index);
    void linger_then_stop(std::size_t index);
    void stop_after(std::size_t index, std::chrono::milliseconds linger);
    void notify(std::size_t index, bool running);

    core::Scheduler& scheduler_;
    std::vector<Feed> feeds_;
    std::chrono::milliseconds linger_ = kDefaultLinger;
    /// Shared, so a listener that replaces itself while it runs stays alive.
    std::shared_ptr<Listener> listener_;
};

/// A reader's hold on a feed; dropping it releases the feed.
class Lease {
public:
    Lease() = default;
    ~Lease() { reset(); }

    Lease(const Lease&) = delete;
    Lease& operator=(const Lease&) = delete;
    Lease(Lease&& other) noexcept : feeds_(std::move(other.feeds_)), index_(other.index_) {
        other.feeds_.reset();
    }
    Lease& operator=(Lease&& other) noexcept {
        if (this != &other) {
            reset();
            feeds_ = std::move(other.feeds_);
            index_ = other.index_;
            other.feeds_.reset();
        }
        return *this;
    }

private:
    friend class Feeds;
    Lease(std::weak_ptr<Feeds> feeds, std::size_t index) noexcept
        : feeds_(std::move(feeds)), index_(index) {}

    void reset() noexcept;

    std::weak_ptr<Feeds> feeds_;
    std::size_t index_ = 0;
};

} // namespace lunebar::services
