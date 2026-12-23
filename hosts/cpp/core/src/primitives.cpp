#include "lunebar/core/primitives.hpp"

#include <exception>
#include <utility>

namespace lunebar::core {

ReadyGate::ReadyGate() : state_(std::make_shared<State>()) {
}

ReadyGate::~ReadyGate() {
    if (state_->status == State::Status::Pending) {
        mark_failed(Error::cancelled("ready gate destroyed"));
    }
}

bool ReadyGate::is_ready() const noexcept {
    return state_->status == State::Status::Ready;
}

std::size_t ReadyGate::waiter_count() const noexcept {
    return state_->waiters.size();
}

void ReadyGate::mark_ready() {
    if (state_->status != State::Status::Pending) {
        return;
    }
    state_->status = State::Status::Ready;
    for (const auto& waiter : std::exchange(state_->waiters, {})) {
        waiter.done.set_done();
    }
}

void ReadyGate::mark_failed(const Error& err) {
    if (state_->status != State::Status::Pending) {
        return;
    }
    state_->status = State::Status::Failed;
    state_->failure = std::make_exception_ptr(err);
    for (const auto& waiter : std::exchange(state_->waiters, {})) {
        waiter.done.set_error(err);
    }
}

void ReadyGate::reset() {
    state_->status = State::Status::Pending;
    state_->failure = nullptr;
}

Task<void> ReadyGate::wait(Scheduler& scheduler, std::stop_token stop) {
    if (state_->status == State::Status::Ready) {
        co_return;
    }
    if (state_->status == State::Status::Failed) {
        std::rethrow_exception(state_->failure);
    }
    co_await await_callback<void>(
        scheduler, std::move(stop), [state = state_](const Completion<void>& done) {
            const std::uint64_t id = state->next_waiter_id++;
            state->waiters.push_back({id, done});
            // Weak: the gate's waiters hold this operation, so a strong ref would be a cycle.
            return [weak = std::weak_ptr<State>(state), id]() {
                if (const auto live = weak.lock()) {
                    std::erase_if(live->waiters, [id](const Waiter& w) { return w.id == id; });
                }
            };
        });
}

Task<void> ReadyGate::wait(Scheduler& scheduler, std::chrono::milliseconds timeout,
                           std::stop_token stop) {
    co_await within(scheduler, timeout, std::move(stop),
                    [this, &scheduler](std::stop_token child_stop) {
                        return wait(scheduler, std::move(child_stop));
                    });
}

} // namespace lunebar::core
