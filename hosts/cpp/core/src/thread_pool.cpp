#include "lunebar/core/thread_pool.hpp"

#include "lunebar/core/assert.hpp"

#include <algorithm>

namespace lunebar::core {

std::size_t ThreadPool::default_worker_count() noexcept {
    const auto hw = static_cast<std::size_t>(std::thread::hardware_concurrency());
    return std::clamp<std::size_t>(hw / 2, 2, 8);
}

ThreadPool::ThreadPool(std::size_t workers) {
    LUNEBAR_PRE(workers > 0, "ThreadPool requires at least one worker");
    workers_.reserve(workers);
    for (std::size_t i = 0; i < workers; ++i) {
        workers_.emplace_back([this](const std::stop_token& stop) { worker_loop(stop); });
    }
}

ThreadPool::~ThreadPool() {
    {
        std::scoped_lock lock(mutex_);
        stopping_ = true;
        queue_.clear();
    }
    for (auto& w : workers_) {
        w.request_stop();
    }
    cv_.notify_all();
    // `std::jthread` destructors join all workers cleanly.
}

bool ThreadPool::enqueue(std::move_only_function<void()> job) {
    {
        std::scoped_lock lock(mutex_);
        if (stopping_) {
            return false;
        }
        queue_.push_back(std::move(job));
    }
    cv_.notify_one();
    return true;
}

void ThreadPool::worker_loop(const std::stop_token& stop) {
    while (true) {
        std::move_only_function<void()> job;
        {
            std::unique_lock lock(mutex_);
            cv_.wait(lock, stop, [this]() { return stopping_ || !queue_.empty(); });
            if (stopping_ || stop.stop_requested()) {
                return;
            }
            if (queue_.empty()) {
                continue;
            }
            job = std::move(queue_.front());
            queue_.pop_front();
        }
        c_boundary([&]() { job(); }, [](const Error&) noexcept {});
    }
}

} // namespace lunebar::core
