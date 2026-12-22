#include "lunebar/core/primitives.hpp"

#include <algorithm>
#include <functional>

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
    auto waiters = std::move(state_->waiters);
    state_->waiters.clear();
    for (auto& w : waiters) {
        if (w->done || w->destroyed) {
            continue;
        }
        w->done = true;
        w->succeeded = true;
        w->scheduler->post([w]() {
            if (!w->destroyed) {
                w->continuation.resume();
            }
        });
    }
}

void ReadyGate::mark_failed(const Error& err) {
    if (state_->status != State::Status::Pending) {
        return;
    }
    state_->status = State::Status::Failed;
    state_->failure = err;
    auto waiters = std::move(state_->waiters);
    state_->waiters.clear();
    for (auto& w : waiters) {
        if (w->done || w->destroyed) {
            continue;
        }
        w->done = true;
        w->error = err;
        w->scheduler->post([w]() {
            if (!w->destroyed) {
                w->continuation.resume();
            }
        });
    }
}

void ReadyGate::reset() {
    state_->status = State::Status::Pending;
    state_->failure.reset();
}

Task<void> ReadyGate::wait(Scheduler& scheduler, std::stop_token stop) {
    if (state_->status == State::Status::Ready) {
        co_return;
    }
    if (state_->status == State::Status::Failed) {
        throw *state_->failure;
    }
    if (stop.stop_requested()) {
        throw Error::cancelled();
    }

    struct GateAwaiter {
        std::shared_ptr<State> gate_state;
        Scheduler& scheduler;
        std::stop_token stop;
        std::shared_ptr<Waiter> waiter = std::make_shared<Waiter>();
        std::optional<std::stop_callback<std::function<void()>>> stop_cb = std::nullopt;

        ~GateAwaiter() {
            waiter->destroyed = true;
            stop_cb.reset();
            std::erase(gate_state->waiters, waiter);
        }

        [[nodiscard]] bool await_ready() const noexcept {
            return gate_state->status != State::Status::Pending || stop.stop_requested();
        }

        void await_suspend(std::coroutine_handle<> h) {
            waiter->scheduler = &scheduler;
            waiter->continuation = h;
            gate_state->waiters.push_back(waiter);

            auto gs = gate_state;
            auto w = waiter;
            stop_cb.emplace(stop, [gs, w, sched = &scheduler]() {
                sched->post([gs, w]() {
                    if (w->done || w->destroyed) {
                        return;
                    }
                    w->done = true;
                    w->error = Error::cancelled();
                    std::erase(gs->waiters, w);
                    w->continuation.resume();
                });
            });
        }

        void await_resume() const {
            if (waiter->succeeded) {
                return;
            }
            if (waiter->error.has_value()) {
                throw *waiter->error;
            }
            if (stop.stop_requested()) {
                throw Error::cancelled();
            }
            if (gate_state->status == State::Status::Failed) {
                throw *gate_state->failure;
            }
        }
    };

    co_await GateAwaiter{state_, scheduler, std::move(stop)};
}

Task<void> ReadyGate::wait(Scheduler& scheduler, std::chrono::milliseconds timeout,
                           std::stop_token stop) {
    co_await within(scheduler, timeout, std::move(stop),
                    [this, &scheduler](std::stop_token child_stop) {
                        return wait(scheduler, std::move(child_stop));
                    });
}

} // namespace lunebar::core
