#pragma once

#include <giomm/init.h>
#include <giomm/subprocess.h>
#include <glibmm/main.h>

#include <chrono>
#include <functional>
#include <thread>

namespace lunebar::testing {

using namespace std::chrono_literals;

/// A private main context made the thread default, so GIO callbacks land on it.
class TestContext {
public:
    TestContext() : context_((Gio::init(), Glib::MainContext::create())) {
        context_->push_thread_default();
    }
    ~TestContext() { context_->pop_thread_default(); }

    TestContext(const TestContext&) = delete;
    TestContext& operator=(const TestContext&) = delete;

    [[nodiscard]] const Glib::RefPtr<Glib::MainContext>& get() const { return context_; }

    /// Iterates the context until `done()` or `limit` passes. Returns whether `done()` held.
    bool pump(const std::function<bool()>& done, std::chrono::milliseconds limit = 2s) const {
        const auto deadline = std::chrono::steady_clock::now() + limit;
        while (!done()) {
            if (std::chrono::steady_clock::now() >= deadline) {
                return false;
            }
            context_->iteration(false);
            // GIO initializes some objects on a worker thread, whose thread-default context is
            // the global one (an `ObjectManagerClient` subscribes to its signals there).
            Glib::MainContext::get_default()->iteration(false);
            std::this_thread::sleep_for(1ms);
        }
        return true;
    }

    /// Kills `proc`, iterates until it is reaped, and releases it, so GLib finalizes the object
    /// before the test ends (a live child would otherwise show up as a leak).
    void reap(Glib::RefPtr<Gio::Subprocess>& proc) const {
        proc->force_exit();
        (void)pump([&proc] { return proc->get_identifier().empty(); });
        proc.reset();
        pump_for(10ms);
    }

    /// Iterates for `span` regardless, to let any late callback fire.
    void pump_for(std::chrono::milliseconds span) const {
        (void)pump([] { return false; }, span);
    }

private:
    Glib::RefPtr<Glib::MainContext> context_;
};

} // namespace lunebar::testing
