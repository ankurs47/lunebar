#include "lunebar/core/task.hpp"

#include <algorithm>
#include <vector>

namespace lunebar::core {

TaskScope::TaskScope() : state_(std::make_shared<State>()) {
}

TaskScope::~TaskScope() {
    state_->closing = true;
    stop_source_.request_stop();

    // Destroy any child coroutines that remain suspended after stop was requested.
    while (!state_->active.empty()) {
        auto it =
            std::find_if(state_->active.begin(), state_->active.end(),
                         [&](const auto& entry) { return entry.first != state_->running_id; });
        if (it == state_->active.end()) {
            break;
        }
        auto handle = it->second;
        state_->active.erase(it);
        handle.destroy();
    }
}

void TaskScope::request_stop() noexcept {
    stop_source_.request_stop();
}

std::size_t TaskScope::active_count() const noexcept {
    return state_->active.size();
}

void TaskScope::spawn(Task<void> task, OnError on_error) {
    if (state_->closing) {
        return;
    }
    const std::uint64_t id = state_->next_id++;
    auto root = run_root(state_, id, std::move(task), std::move(on_error));
    root.handle.promise().state = state_;
    root.handle.promise().id = id;
    state_->active.emplace(id, root.handle);

    auto state = state_;
    const std::uint64_t prev_running = state->running_id;
    state->running_id = id;
    root.handle.resume();
    state->running_id = prev_running;
}

TaskScope::RootTask TaskScope::run_root(std::shared_ptr<State> state, std::uint64_t id,
                                        Task<void> task, OnError on_error) {
    // Keep state and id live through coroutine lifetime via promise fields.
    (void)state;
    (void)id;
    try {
        co_await std::move(task);
    } catch (const Error& err) {
        if (err.kind() != ErrorKind::Cancelled && on_error) {
            c_boundary([&]() { on_error(err); }, [](const Error&) noexcept {});
        }
    } catch (const std::exception& exc) {
        if (on_error) {
            Error wrapped = Error::failed(exc.what());
            c_boundary([&]() { on_error(wrapped); }, [](const Error&) noexcept {});
        }
    } catch (...) {
        if (on_error) {
            Error wrapped = Error::failed("unknown task exception");
            c_boundary([&]() { on_error(wrapped); }, [](const Error&) noexcept {});
        }
    }
}

namespace {

struct SleepState {
    Scheduler* scheduler = nullptr;
    TimerId timer_id = 0;
    std::coroutine_handle<> continuation;
    bool done = false;
    bool cancelled = false;
    bool destroyed = false;
};

struct SleepAwaiter {
    Scheduler& scheduler;
    std::chrono::milliseconds delay;
    std::stop_token stop;
    std::shared_ptr<SleepState> state = std::make_shared<SleepState>();
    std::optional<std::stop_callback<std::function<void()>>> stop_cb = std::nullopt;

    ~SleepAwaiter() {
        state->destroyed = true;
        stop_cb.reset();
        if (state->timer_id != 0 && state->scheduler != nullptr) {
            state->scheduler->cancel_timer(state->timer_id);
            state->timer_id = 0;
        }
    }

    [[nodiscard]] bool await_ready() const noexcept { return stop.stop_requested(); }

    void await_suspend(std::coroutine_handle<> h) {
        state->scheduler = &scheduler;
        state->continuation = h;

        auto st = state;
        state->timer_id = scheduler.after(delay, [st]() {
            if (st->done || st->destroyed) {
                return;
            }
            st->done = true;
            st->timer_id = 0;
            st->continuation.resume();
        });

        stop_cb.emplace(stop, [st, sched = &scheduler]() {
            // Always marshal cancellation onto the scheduler's thread to avoid cross-thread races
            // on `st` and `cancel_timer`.
            sched->post([st]() {
                if (st->done || st->destroyed) {
                    return;
                }
                st->done = true;
                st->cancelled = true;
                if (st->timer_id != 0 && st->scheduler != nullptr) {
                    st->scheduler->cancel_timer(st->timer_id);
                    st->timer_id = 0;
                }
                st->continuation.resume();
            });
        });
    }

    void await_resume() const {
        if (state->cancelled || stop.stop_requested()) {
            throw Error::cancelled();
        }
    }
};

} // namespace

Task<void> sleep_for(Scheduler& scheduler, std::chrono::milliseconds delay, std::stop_token stop) {
    co_await SleepAwaiter{scheduler, delay, std::move(stop)};
}

} // namespace lunebar::core
