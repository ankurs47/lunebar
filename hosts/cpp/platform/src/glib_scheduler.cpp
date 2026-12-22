#include "lunebar/platform/glib_scheduler.hpp"

#include "lunebar/core/assert.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"

#include <algorithm>
#include <limits>
#include <memory>

namespace lunebar::platform {

namespace {

/// A callback from GLib is a C boundary: nothing may unwind into the main loop.
void run_job(std::move_only_function<void()>& job) noexcept {
    core::c_boundary([&job]() { job(); },
                     [](const core::Error& err) noexcept {
                         core::log_error("scheduler", "task failed: {}", err.what());
                     });
}

} // namespace

GlibScheduler::GlibScheduler(Glib::RefPtr<Glib::MainContext> context)
    : context_(std::move(context)), owner_(std::this_thread::get_id()) {
    LUNEBAR_PRE(context_, "GlibScheduler needs a main context");
}

GlibScheduler::~GlibScheduler() {
    LUNEBAR_PRE(on_owner_thread(), "GlibScheduler is destroyed on the thread that made it");
    // Timers capture `this`; none may fire once the scheduler is gone. Posted and idle jobs do not
    // refer to the scheduler, so those still queued run (or not) with the context.
    for (auto& [id, source] : timers_) {
        source->destroy();
    }
}

core::Clock::time_point GlibScheduler::now() const {
    return core::Clock::now();
}

bool GlibScheduler::on_owner_thread() const noexcept {
    return std::this_thread::get_id() == owner_;
}

void GlibScheduler::post(std::move_only_function<void()> fn) {
    // `sigc::slot` needs a copyable functor, so the move-only job is shared.
    auto job = std::make_shared<std::move_only_function<void()>>(std::move(fn));
    auto source = Glib::IdleSource::create();
    source->set_priority(G_PRIORITY_DEFAULT);
    source->connect([job]() {
        run_job(*job);
        return false;
    });
    source->attach(context_);
}

namespace {

// GDK redraws at G_PRIORITY_HIGH_IDLE + 20, so a job "before the draw" is one step ahead of it.
int glib_priority(core::IdlePriority priority) noexcept {
    switch (priority) {
    case core::IdlePriority::BeforeDraw:
        return G_PRIORITY_HIGH_IDLE + 19;
    case core::IdlePriority::Default:
        return G_PRIORITY_DEFAULT_IDLE;
    case core::IdlePriority::Low:
        return G_PRIORITY_LOW;
    }
    return G_PRIORITY_DEFAULT_IDLE;
}

} // namespace

core::TimerId GlibScheduler::idle(core::IdlePriority priority, std::move_only_function<void()> fn) {
    LUNEBAR_PRE(on_owner_thread(), "GlibScheduler::idle belongs to the owner thread");
    const core::TimerId id = next_id_++;
    auto job = std::make_shared<std::move_only_function<void()>>(std::move(fn));
    auto source = Glib::IdleSource::create();
    source->set_priority(glib_priority(priority));
    source->connect([this, id, job]() {
        timers_.erase(id);
        run_job(*job);
        return false;
    });
    timers_.emplace(id, source);
    source->attach(context_);
    return id;
}

core::TimerId GlibScheduler::after(std::chrono::milliseconds delay,
                                   std::move_only_function<void()> fn) {
    LUNEBAR_PRE(on_owner_thread(), "GlibScheduler::after belongs to the owner thread");
    const core::TimerId id = next_id_++;
    const auto millis =
        std::clamp<std::int64_t>(delay.count(), 0, std::numeric_limits<unsigned>::max());

    auto job = std::make_shared<std::move_only_function<void()>>(std::move(fn));
    auto source = Glib::TimeoutSource::create(static_cast<unsigned>(millis));
    source->connect([this, id, job]() {
        timers_.erase(id);
        run_job(*job);
        return false;
    });
    // Tracked before it is attached, so a timer that captures `this` is never left untracked.
    timers_.emplace(id, source);
    source->attach(context_);
    return id;
}

void GlibScheduler::cancel_timer(core::TimerId id) {
    LUNEBAR_PRE(on_owner_thread(), "GlibScheduler::cancel_timer belongs to the owner thread");
    const auto it = timers_.find(id);
    if (it == timers_.end()) {
        return;
    }
    it->second->destroy();
    timers_.erase(it);
}

} // namespace lunebar::platform
