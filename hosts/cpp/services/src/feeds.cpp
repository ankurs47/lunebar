#include "lunebar/services/feeds.hpp"

#include <algorithm>
#include <utility>

namespace lunebar::services {

using std::chrono::milliseconds;

std::shared_ptr<Feeds> Feeds::make(core::Scheduler& scheduler,
                                   const std::vector<std::string_view>& names) {
    return std::shared_ptr<Feeds>(new Feeds(scheduler, names));
}

std::shared_ptr<Feeds> Feeds::for_table(core::Scheduler& scheduler,
                                        const contract::services::ServiceTable& table) {
    std::vector<std::string_view> names;
    for (const auto& field : table.fields) {
        if (!field.feed.empty() && !std::ranges::contains(names, field.feed)) {
            names.push_back(field.feed);
        }
    }
    // A hold (`svc.<name>.hold('live')`) is a feed with no fields.
    for (const auto hold : table.holds) {
        if (!std::ranges::contains(names, hold)) {
            names.push_back(hold);
        }
    }
    return make(scheduler, names);
}

Feeds::Feeds(core::Scheduler& scheduler, const std::vector<std::string_view>& names)
    : scheduler_(scheduler) {
    feeds_.reserve(names.size());
    for (const auto name : names) {
        feeds_.emplace_back(name);
    }
}

namespace {

Feeds::State state_of(bool running, std::size_t leases) {
    if (!running) {
        return Feeds::State::Stopped;
    }
    return leases == 0 ? Feeds::State::Lingering : Feeds::State::Running;
}

} // namespace

Feeds::~Feeds() = default;

std::vector<Feeds::Description> Feeds::describe() const {
    std::vector<Description> described;
    described.reserve(feeds_.size());
    for (const auto& feed : feeds_) {
        described.push_back({feed.name, state_of(feed.running, feed.leases), feed.leases});
    }
    return described;
}

bool Feeds::running(std::string_view name) const {
    const auto found = std::ranges::find(feeds_, name, &Feed::name);
    return found != feeds_.end() && found->running;
}

Feeds::Feed* Feeds::find(std::string_view name) {
    const auto found = std::ranges::find(feeds_, name, &Feed::name);
    return found != feeds_.end() ? &*found : nullptr;
}

std::optional<Lease> Feeds::acquire(std::string_view name) {
    auto* const feed = find(name);
    if (feed == nullptr) {
        return std::nullopt;
    }
    const auto index = static_cast<std::size_t>(feed - feeds_.data());
    ++feed->leases;
    feed->linger.reset();
    start(index);
    return Lease(weak_from_this(), index);
}

void Feeds::touch(std::string_view name) {
    auto* const feed = find(name);
    if (feed == nullptr) {
        return;
    }
    const auto index = static_cast<std::size_t>(feed - feeds_.data());
    feed->touched_until = scheduler_.now() + std::max(linger_, kMinTouch);
    start(index);
    if (feed->leases == 0) {
        linger_then_stop(index);
    }
}

void Feeds::release(std::size_t index) {
    auto& feed = feeds_[index];
    feed.leases -= std::min<std::size_t>(feed.leases, 1);
    if (feed.leases == 0) {
        linger_then_stop(index);
    }
}

void Feeds::start(std::size_t index) {
    if (!std::exchange(feeds_[index].running, true)) {
        notify(index, true);
    }
}

void Feeds::stop(std::size_t index) {
    feeds_[index].linger.reset();
    if (std::exchange(feeds_[index].running, false)) {
        notify(index, false);
    }
}

// Stops the feed after the linger period or what is left of the last touch, whichever is longer;
// at once when both are over.
void Feeds::linger_then_stop(std::size_t index) {
    milliseconds left{0};
    if (const auto touched = feeds_[index].touched_until) {
        left =
            std::max(milliseconds{0}, std::chrono::ceil<milliseconds>(*touched - scheduler_.now()));
    }
    stop_after(index, std::max(linger_, left));
}

void Feeds::stop_after(std::size_t index, milliseconds linger) {
    feeds_[index].linger.reset();
    if (linger == milliseconds{0}) {
        stop(index);
        return;
    }
    feeds_[index].linger =
        core::ScopedTimer(scheduler_, scheduler_.after(linger, [weak = weak_from_this(), index] {
            if (const auto feeds = weak.lock()) {
                feeds->stop(index);
            }
        }));
}

void Feeds::notify(std::size_t index, bool running) {
    // Held for the call: a listener may replace itself.
    if (const auto listener = listener_; listener && *listener) {
        (*listener)(feeds_[index].name, running);
    }
}

void Lease::reset() noexcept {
    if (const auto feeds = feeds_.lock()) {
        feeds->release(index_);
    }
    feeds_.reset();
}

} // namespace lunebar::services
