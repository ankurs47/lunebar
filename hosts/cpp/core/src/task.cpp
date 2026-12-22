#include "lunebar/core/task.hpp"

#include "lunebar/core/async_op.hpp"

#include <algorithm>

namespace lunebar::core {

TaskScope::TaskScope() : state_(std::make_shared<State>()) {
}

TaskScope::~TaskScope() {
    state_->closing = true;
    stop_source_.request_stop();

    // Destroy any child coroutines that remain suspended after stop was requested.
    while (!state_->active.empty()) {
        auto it = std::ranges::find_if(
            state_->active, [&](const auto& entry) { return entry.first != state_->running_id; });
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
    } catch (...) {
        const Error err = current_exception_as_error();
        if (err.kind() != ErrorKind::Cancelled && on_error) {
            c_boundary([&]() { on_error(err); }, [](const Error&) noexcept {});
        }
    }
}

Task<void> sleep_for(Scheduler& scheduler, std::chrono::milliseconds delay, std::stop_token stop) {
    co_await await_callback<void>(
        scheduler, std::move(stop), [&scheduler, delay](const Completion<void>& done) {
            const TimerId timer = scheduler.after(delay, [done]() { done.set_done(); });
            return [&scheduler, timer]() { scheduler.cancel_timer(timer); };
        });
}

} // namespace lunebar::core
