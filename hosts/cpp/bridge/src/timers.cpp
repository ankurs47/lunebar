#include "functions.hpp"
#include "resources.hpp"

#include <algorithm>

namespace lunebar::bridge {

using contract::Args;
using contract::Value;

std::chrono::milliseconds timer_delay(std::int64_t ms, bool coarse) noexcept {
    const auto limited = std::clamp<std::int64_t>(ms, 0, kLongestTimer.count());
    constexpr std::int64_t kSecond = 1000;
    const auto rounded = coarse ? (limited + kSecond - 1) / kSecond * kSecond : limited;
    return std::chrono::milliseconds{std::min<std::int64_t>(rounded, kLongestTimer.count())};
}

void register_timers(Registrar& registrar, Bridge& bridge) {
    registrar.register_subscription(
        "timeout", [&bridge](std::span<const Value> raw, contract::bindings::EventEmitter events) {
            const Args args("timeout", raw);
            const auto delay = timer_delay(args.i64(0), args.bool_val(1));
            auto& scheduler = bridge.scheduler();
            const auto id = scheduler.after(
                delay, [events = std::move(events)]() mutable { events.emit("ended", Value()); });
            return std::make_unique<TimerResource>(core::ScopedTimer(scheduler, id));
        });
}

} // namespace lunebar::bridge
