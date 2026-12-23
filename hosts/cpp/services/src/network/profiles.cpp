#include "lunebar/services/network/profiles.hpp"

#include "lunebar/core/error.hpp"
#include "lunebar/core/log.hpp"

#include <format>

namespace lunebar::services::network {

namespace {

// The profile a failed join added may already be gone.
core::Task<void> discard(std::shared_ptr<ProfileCalls> calls, std::string profile) {
    try {
        co_await calls->remove(std::move(profile));
    } catch (const core::Error& error) {
        core::log_debug("network", "can't delete the profile of a failed join: {}", error.what());
    }
}

// gcc 16 reports the coroutine frame's slot for the awaited pair as maybe uninitialized where the
// frame is destroyed, on every path that rethrows; it is set before anything can throw.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
core::Task<void> join_new(std::shared_ptr<ProfileCalls> calls, AllSettings settings,
                          WaitActive wait) {
    auto added = co_await calls->add_and_activate(std::move(settings));
    auto [profile, active] = std::move(added);
    std::exception_ptr failure;
    try {
        co_await wait(std::move(active));
    } catch (const core::Error&) {
        failure = std::current_exception();
    }
    // Not in the handler: a coroutine can't suspend there.
    if (failure) {
        co_await discard(std::move(calls), std::move(profile));
        std::rethrow_exception(failure);
    }
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

} // namespace

core::Task<void> join(std::shared_ptr<ProfileCalls> calls, JoinTarget target, WaitActive wait) {
    if (auto* const saved = std::get_if<std::string>(&target)) {
        co_await wait(co_await calls->activate(std::move(*saved)));
        co_return;
    }
    co_await join_new(std::move(calls), std::move(std::get<AllSettings>(target)), std::move(wait));
}

core::Task<void> remove_all(std::shared_ptr<ProfileCalls> calls,
                            std::vector<std::string> profiles) {
    std::vector<std::string> failures;
    for (const auto& profile : profiles) {
        try {
            co_await calls->remove(profile);
        } catch (const core::Error& error) {
            failures.emplace_back(error.what());
        }
    }
    if (!failures.empty()) {
        throw core::Error::failed(std::format("{} of {} profiles stayed: {}", failures.size(),
                                              profiles.size(), failures.front()));
    }
}

} // namespace lunebar::services::network
