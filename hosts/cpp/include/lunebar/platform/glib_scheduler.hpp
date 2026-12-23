#pragma once

#include "lunebar/core/scheduler.hpp"

#include <glibmm/main.h>
#include <glibmm/refptr.h>

#include <thread>
#include <unordered_map>

namespace lunebar::platform {

/// `core::Scheduler` on a GLib main context.
///
/// `post` is thread-safe. `idle`, `after`, `cancel_timer` and destruction belong to the thread
/// that created the scheduler. GIO callbacks run on the thread-default context at the time of the
/// call, which must be this scheduler's context (the default one in the bar).
class GlibScheduler final : public core::Scheduler {
public:
    explicit GlibScheduler(
        Glib::RefPtr<Glib::MainContext> context = Glib::MainContext::get_default());
    ~GlibScheduler() override;

    GlibScheduler(const GlibScheduler&) = delete;
    GlibScheduler& operator=(const GlibScheduler&) = delete;
    GlibScheduler(GlibScheduler&&) = delete;
    GlibScheduler& operator=(GlibScheduler&&) = delete;

    [[nodiscard]] core::Clock::time_point now() const override;
    void post(std::move_only_function<void()> fn) override;
    [[nodiscard]] core::TimerId idle(core::IdlePriority priority,
                                     std::move_only_function<void()> fn) override;
    [[nodiscard]] core::TimerId after(std::chrono::milliseconds delay,
                                      std::move_only_function<void()> fn) override;
    void cancel_timer(core::TimerId id) override;

private:
    [[nodiscard]] bool on_owner_thread() const noexcept;

    Glib::RefPtr<Glib::MainContext> context_;
    std::thread::id owner_;
    core::TimerId next_id_ = 1;
    std::unordered_map<core::TimerId, Glib::RefPtr<Glib::Source>> timers_;
};

} // namespace lunebar::platform
