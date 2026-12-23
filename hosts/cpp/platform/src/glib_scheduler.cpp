#include "lunebar/platform/glib_scheduler.hpp"

#include "lunebar/core/assert.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"

#include <algorithm>
#include <limits>
#include <memory>

#if defined(__SANITIZE_THREAD__)
#define LUNEBAR_TSAN 1
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define LUNEBAR_TSAN 1
#endif
#endif
#ifdef LUNEBAR_TSAN
#include <sanitizer/tsan_interface.h>
#endif

namespace lunebar::platform {

namespace {

// GLib's source list is locked where TSan can't see it, so the handoff of a posted job from the
// thread that made it to the main loop is told to TSan here, on the job's address.
void release_job([[maybe_unused]] void* job) noexcept {
#ifdef LUNEBAR_TSAN
    __tsan_release(job);
#endif
}

void acquire_job([[maybe_unused]] void* job) noexcept {
#ifdef LUNEBAR_TSAN
    __tsan_acquire(job);
#endif
}

/// A job, shared because a `sigc::slot` needs a copyable functor and the job is move-only. Running
/// it is a C boundary from GLib: nothing may unwind into the main loop.
class SharedJob {
public:
    explicit SharedJob(std::move_only_function<void()> job)
        : job_(std::make_shared<std::move_only_function<void()>>(std::move(job))) {}

    /// Before the job is handed to GLib.
    void publish() const noexcept { release_job(job_.get()); }

    void run() const noexcept {
        acquire_job(job_.get());
        core::c_boundary([this]() { (*job_)(); },
                         [](const core::Error& err) noexcept {
                             core::log_error("scheduler", "task failed: {}", err.what());
                         });
    }

private:
    std::shared_ptr<std::move_only_function<void()>> job_;
};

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
    const SharedJob job(std::move(fn));
    auto source = Glib::IdleSource::create();
    source->set_priority(G_PRIORITY_DEFAULT);
    source->connect([job]() {
        job.run();
        return false;
    });
    job.publish();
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
    const SharedJob job(std::move(fn));
    auto source = Glib::IdleSource::create();
    source->set_priority(glib_priority(priority));
    source->connect([this, id, job]() {
        timers_.erase(id);
        job.run();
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

    const SharedJob job(std::move(fn));
    auto source = Glib::TimeoutSource::create(static_cast<unsigned>(millis));
    source->connect([this, id, job]() {
        timers_.erase(id);
        job.run();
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
