#include "time_handlers.hpp"

#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/core/task.hpp"
#include "lunebar/core/time.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/platform/dbus/logind.hpp"
#include "lunebar/platform/dbus/signals.hpp"

#include "resources.hpp"

#include <algorithm>
#include <format>

namespace lunebar::bridge {

using contract::HostError;
using contract::Value;
using contract::bindings::EventEmitter;

std::chrono::milliseconds timer_delay(std::int64_t ms, bool coarse) noexcept {
    const auto limited = std::clamp<std::int64_t>(ms, 0, kLongestTimer.count());
    constexpr std::int64_t second = 1000;
    const auto rounded = coarse ? (limited + second - 1) / second * second : limited;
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

// A `resumes` handle: tells when the machine woke from suspend, by logind's
// `PrepareForSleep(false)` on the system bus. Where there is no system bus there is nothing to
// hear.
class ResumesResource final : public contract::Resource {
public:
    ResumesResource(core::Scheduler& scheduler, platform::dbus::Bus bus, EventEmitter events)
        : state_(std::make_shared<platform::dbus::SignalSubscription>()) {
        scope_.spawn(listen, std::weak_ptr(state_), &scheduler, std::move(bus),
                     std::make_shared<EventEmitter>(std::move(events)));
    }

    [[nodiscard]] std::string_view kind() const noexcept override { return "dbus"; }

private:
    static core::Task<void> listen(std::stop_token stop,
                                   std::weak_ptr<platform::dbus::SignalSubscription> weak,
                                   core::Scheduler* scheduler, platform::dbus::Bus bus,
                                   std::shared_ptr<EventEmitter> events) {
        try {
            auto connection = co_await bus.connect(*scheduler, stop);
            const auto state = weak.lock();
            if (!state) {
                co_return;
            }
            *state = platform::dbus::SignalSubscription(
                std::move(connection),
                {.sender = platform::dbus::logind::kName,
                 .iface = platform::dbus::logind::manager().iface,
                 .member = "PrepareForSleep",
                 .path = platform::dbus::logind::manager().path},
                [events](const std::string&, const Glib::VariantContainerBase& parameters) {
                    if (parameters.get_type_string() != "(b)") {
                        return;
                    }
                    Glib::Variant<bool> sleeping;
                    parameters.get_child(sleeping, 0);
                    if (!sleeping.get()) {
                        events->emit("resumed", Value());
                    }
                });
        } catch (const core::Error& error) {
            core::log_debug("power", "no system bus to hear resumes on: {}", error.what());
        }
    }

    std::shared_ptr<platform::dbus::SignalSubscription> state_;
    core::TaskScope scope_;
};

} // namespace

Value TimeHandlers::format_time(std::string format, std::int64_t unix_us,
                                std::optional<std::string> timezone) {
    return {core::format_time(format, unix_us, timezone)};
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

std::unique_ptr<contract::Resource> TimeHandlers::resumes(EventEmitter events) {
    auto bus = bridge_.buses().bus("system");
    if (!bus) {
        throw HostError::invalid(bus.error());
    }
    return std::make_unique<ResumesResource>(bridge_.scheduler(), *std::move(bus),
                                             std::move(events));
}

} // namespace lunebar::bridge
