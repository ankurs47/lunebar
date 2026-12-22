#include "lunebar/platform/glib_scheduler.hpp"

#include "lunebar/core/assert.hpp"
#include "lunebar/core/error.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace lunebar::platform {

namespace {

unsigned int clamp_delay_ms(std::chrono::milliseconds delay) noexcept {
    if (delay.count() <= 0) {
        return 0;
    }
    const auto max_ms =
        static_cast<std::chrono::milliseconds::rep>(std::numeric_limits<unsigned int>::max());
    return static_cast<unsigned int>(std::min(delay.count(), max_ms));
}

} // namespace

GlibScheduler::GlibScheduler(Glib::RefPtr<Glib::MainContext> context)
    : context_(std::move(context)), state_(std::make_shared<State>()) {
    LUNEBAR_PRE(static_cast<bool>(context_), "GlibScheduler requires a non-null MainContext");
}

GlibScheduler::~GlibScheduler() {
    state_->alive.store(false, std::memory_order_release);
    std::unordered_map<core::TimerId, sigc::connection> pending;
    {
        std::scoped_lock lock(state_->mutex);
        pending.swap(state_->timers);
    }
    for (auto& [id, conn] : pending) {
        conn.disconnect();
    }
}

core::Clock::time_point GlibScheduler::now() const {
    return core::Clock::now();
}

void GlibScheduler::post(std::move_only_function<void()> fn) {
    auto state = state_;
    auto holder = std::make_shared<std::move_only_function<void()>>(std::move(fn));
    context_->invoke([state, holder]() -> bool {
        if (!state->alive.load(std::memory_order_acquire)) {
            return false;
        }
        core::c_boundary([&]() { (*holder)(); }, [](const core::Error&) noexcept {});
        return false;
    });
}

void GlibScheduler::idle(std::move_only_function<void()> fn) {
    auto state = state_;
    auto holder = std::make_shared<std::move_only_function<void()>>(std::move(fn));
    context_->signal_idle().connect([state, holder]() -> bool {
        if (!state->alive.load(std::memory_order_acquire)) {
            return false;
        }
        core::c_boundary([&]() { (*holder)(); }, [](const core::Error&) noexcept {});
        return false;
    });
}

core::TimerId GlibScheduler::after(std::chrono::milliseconds delay,
                                   std::move_only_function<void()> fn) {
    auto state = state_;
    auto holder = std::make_shared<std::move_only_function<void()>>(std::move(fn));
    std::scoped_lock lock(state_->mutex);
    const core::TimerId id = state_->next_id++;
    auto conn = context_->signal_timeout().connect(
        [state, id, holder]() -> bool {
            if (!state->alive.load(std::memory_order_acquire)) {
                return false;
            }
            {
                std::scoped_lock inner_lock(state->mutex);
                state->timers.erase(id);
            }
            core::c_boundary([&]() { (*holder)(); }, [](const core::Error&) noexcept {});
            return false;
        },
        clamp_delay_ms(delay));
    state_->timers.emplace(id, std::move(conn));
    return id;
}

void GlibScheduler::cancel_timer(core::TimerId id) {
    sigc::connection conn;
    {
        std::scoped_lock lock(state_->mutex);
        auto it = state_->timers.find(id);
        if (it == state_->timers.end()) {
            return;
        }
        conn = it->second;
        state_->timers.erase(it);
    }
    conn.disconnect();
}

} // namespace lunebar::platform
