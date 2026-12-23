#include "lunebar/app/ipc/instance.hpp"

#include "lunebar/app/ipc/client.hpp"

#include <algorithm>
#include <format>
#include <thread>

namespace lunebar::app::ipc {

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

std::string refusal(const Paths& paths) {
    const auto pid = InstanceLock::holder(paths.lock);
    return std::format("a bar is already running on this display{}; use --replace to replace it",
                       pid ? std::format(" (pid {})", *pid) : std::string());
}

// Asks the running bar to quit, until one hears: a bar that is not listening yet may be starting.
bool asked_to_quit(const Paths& paths, Clock::time_point deadline) {
    const auto left =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now());
    const auto sent = send(paths.socket, Request::of("quit"), std::max(left, 1ms));
    return sent || sent.error().kind != Failure::Kind::NoBar;
}

} // namespace

std::expected<InstanceLock, std::string> claim(const Paths& paths, bool replace,
                                               std::chrono::milliseconds wait) {
    if (const auto error = paths.create_dir()) {
        return std::unexpected(std::format("can't make the socket's folder: {}", error.message()));
    }
    auto taken = InstanceLock::try_take(paths.lock);
    if (!taken) {
        return std::unexpected(std::move(taken).error());
    }
    if (*taken) {
        return std::move(**taken);
    }
    if (!replace) {
        return std::unexpected(refusal(paths));
    }
    const auto deadline = Clock::now() + wait;
    bool asked = false;
    while (true) {
        asked = asked || asked_to_quit(paths, deadline);
        taken = InstanceLock::try_take(paths.lock);
        if (!taken) {
            return std::unexpected(std::move(taken).error());
        }
        if (*taken) {
            return std::move(**taken);
        }
        if (Clock::now() > deadline) {
            return std::unexpected(
                std::format("the running bar didn't quit within {} s",
                            std::chrono::duration_cast<std::chrono::seconds>(wait).count()));
        }
        std::this_thread::sleep_for(50ms);
    }
}

} // namespace lunebar::app::ipc
