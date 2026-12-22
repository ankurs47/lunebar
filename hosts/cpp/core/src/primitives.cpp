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
        if (w->timer_id != 0 && w->scheduler != nullptr) {
            w->scheduler->cancel_timer(w->timer_id);
            w->timer_id = 0;
        }
        w->scheduler->post([w]() {
            if (!w->destroyed) {
                w->continuation.resume();
            }
        });
    }
}

void ReadyGate::mark_failed(Error err) {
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
        if (w->timer_id != 0 && w->scheduler != nullptr) {
            w->scheduler->cancel_timer(w->timer_id);
            w->timer_id = 0;
        }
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

Task<void> ReadyGate::wait(Scheduler& scheduler, std::chrono::milliseconds timeout,
                           std::stop_token stop) {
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
        std::chrono::milliseconds timeout;
        std::stop_token stop;
        std::shared_ptr<Waiter> waiter = std::make_shared<Waiter>();
        std::optional<std::stop_callback<std::function<void()>>> stop_cb = std::nullopt;

        ~GateAwaiter() {
            waiter->destroyed = true;
            stop_cb.reset();
            std::erase(gate_state->waiters, waiter);
            if (waiter->timer_id != 0 && waiter->scheduler != nullptr) {
                waiter->scheduler->cancel_timer(waiter->timer_id);
                waiter->timer_id = 0;
            }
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
            waiter->timer_id = scheduler.after(timeout, [gs, w]() {
                if (w->done || w->destroyed) {
                    return;
                }
                w->done = true;
                w->timer_id = 0;
                w->error = Error::failed("timed out waiting for ready", "Timed out");
                std::erase(gs->waiters, w);
                w->continuation.resume();
            });

            stop_cb.emplace(stop, [gs, w, sched = &scheduler]() {
                sched->post([gs, w]() {
                    if (w->done || w->destroyed) {
                        return;
                    }
                    w->done = true;
                    w->error = Error::cancelled();
                    std::erase(gs->waiters, w);
                    if (w->timer_id != 0 && w->scheduler != nullptr) {
                        w->scheduler->cancel_timer(w->timer_id);
                        w->timer_id = 0;
                    }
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

    co_await GateAwaiter{state_, scheduler, timeout, std::move(stop)};
}

Backoff::Backoff(std::chrono::milliseconds initial, std::chrono::milliseconds max_delay) noexcept
    : initial_(initial), max_(std::max(initial, max_delay)), current_(initial) {
}

std::chrono::milliseconds Backoff::next() noexcept {
    auto delay = current_;
    const auto doubled = current_.count() > max_.count() / 2
                             ? max_
                             : std::chrono::milliseconds(current_.count() * 2);
    current_ = std::min(doubled, max_);
    return delay;
}

void Backoff::reset() noexcept {
    current_ = initial_;
}

} // namespace lunebar::core
