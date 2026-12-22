#include "time_handlers.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/time.hpp"

#include "resources.hpp"

#include <algorithm>
#include <format>

namespace lunebar::bridge {

using contract::HostError;
using contract::Value;
using contract::bindings::EventEmitter;

std::chrono::milliseconds timer_delay(std::int64_t ms, bool coarse) noexcept {
    const auto limited = std::clamp<std::int64_t>(ms, 0, kLongestTimer.count());
    constexpr std::int64_t kSecond = 1000;
    const auto rounded = coarse ? (limited + kSecond - 1) / kSecond * kSecond : limited;
    return std::chrono::milliseconds{std::min<std::int64_t>(rounded, kLongestTimer.count())};
}

namespace {

core::IdlePriority idle_priority(std::string_view name) {
    if (name == "before_draw") {
        return core::IdlePriority::BeforeDraw;
    }
    if (name == "low") {
        return core::IdlePriority::Low;
    }
    throw HostError::invalid(std::format("no priority '{}'", name));
}

} // namespace

Value TimeHandlers::format_time(std::string format, std::int64_t unix_us,
                                std::optional<std::string> timezone) {
    return Value(core::format_time(format, unix_us, timezone));
}

std::unique_ptr<contract::Resource> TimeHandlers::timeout(std::int64_t ms, bool coarse,
                                                          EventEmitter events) {
    auto& scheduler = bridge_.scheduler();
    const auto id =
        scheduler.after(timer_delay(ms, coarse),
                        [events = std::move(events)]() mutable { events.emit("ended", Value()); });
    return std::make_unique<TimerResource>(core::ScopedTimer(scheduler, id));
}

std::unique_ptr<contract::Resource> TimeHandlers::idle(std::string priority, EventEmitter events) {
    auto& scheduler = bridge_.scheduler();
    const auto id = scheduler.idle(idle_priority(priority), [events = std::move(events)]() mutable {
        events.emit("ended", Value());
    });
    return std::make_unique<TimerResource>(core::ScopedTimer(scheduler, id));
}

std::unique_ptr<contract::Resource> TimeHandlers::resumes(EventEmitter /*events*/) {
    return std::make_unique<TimerResource>(core::ScopedTimer());
}

} // namespace lunebar::bridge
