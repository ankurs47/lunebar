#pragma once

#include "lunebar/core/scheduler.hpp"

#include <glibmm/main.h>
#include <glibmm/refptr.h>
#include <sigc++/connection.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace lunebar::platform {

/// `core::Scheduler` backed by a `Glib::MainContext`.
class GlibScheduler final : public core::Scheduler {
public:
    explicit GlibScheduler(
        Glib::RefPtr<Glib::MainContext> context = Glib::MainContext::get_default());
    ~GlibScheduler() override;

    GlibScheduler(const GlibScheduler&) = delete;
    GlibScheduler& operator=(const GlibScheduler&) = delete;

    [[nodiscard]] core::Clock::time_point now() const override;
    void post(std::move_only_function<void()> fn) override;
    void idle(std::move_only_function<void()> fn) override;
    [[nodiscard]] core::TimerId after(std::chrono::milliseconds delay,
                                      std::move_only_function<void()> fn) override;
    void cancel_timer(core::TimerId id) override;

    [[nodiscard]] const Glib::RefPtr<Glib::MainContext>& context() const noexcept {
        return context_;
    }

private:
    struct State {
        std::atomic<bool> alive{true};
        std::mutex mutex;
        core::TimerId next_id = 1;
        std::unordered_map<core::TimerId, sigc::connection> timers;
    };

    Glib::RefPtr<Glib::MainContext> context_;
    std::shared_ptr<State> state_;
};

} // namespace lunebar::platform
