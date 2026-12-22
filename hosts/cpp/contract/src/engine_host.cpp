#include "lunebar/contract/engine_host.hpp"

#include <utility>

namespace lunebar::contract {

std::string_view describe(Uncaught what) noexcept {
    switch (what) {
    case Uncaught::Callback:
        return "a callback threw";
    case Uncaught::Job:
        return "a promise job threw";
    case Uncaught::Rejection:
        return "a promise nobody handled rejected";
    }
    std::unreachable();
}

void EngineHost::add(std::string name, HostFn fn) {
    functions_.push_back({std::move(name), std::move(fn)});
}

std::optional<Delivery> EngineHost::next_queued() {
    if (queue_.empty()) {
        return std::nullopt;
    }
    auto delivery = std::move(queue_.front());
    queue_.pop_front();
    return delivery;
}

} // namespace lunebar::contract
