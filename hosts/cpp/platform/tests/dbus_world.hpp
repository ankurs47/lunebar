#pragma once

#include "lunebar/core/task.hpp"
#include "lunebar/fakes/private_bus.hpp"
#include "lunebar/platform/dbus/call.hpp"
#include "lunebar/platform/glib_scheduler.hpp"

#include "test_context.hpp"

#include <catch2/catch_test_macros.hpp>

#include <optional>

namespace lunebar::testing {

inline platform::dbus::Object test_object() {
    return {.name = fakes::kName, .path = fakes::kPath, .iface = fakes::kName};
}

template <typename T> struct Outcome {
    std::optional<T> value;
    std::optional<core::Error> error;
    bool done = false;
};

/// Runs `task` on `scope`, recording how it ended.
template <typename T> void run(core::TaskScope& scope, Outcome<T>& outcome, core::Task<T> task) {
    scope.spawn(
        [](core::Task<T> work, Outcome<T>& out) -> core::Task<void> {
            try {
                out.value = co_await std::move(work);
            } catch (const core::Error& error) {
                out.error = error;
            }
            out.done = true;
        },
        std::move(task), outcome);
}

/// A void task as one that answers `true`, for `World::wait`.
inline core::Task<bool> finished(core::Task<void> task) {
    co_await std::move(task);
    co_return true;
}

/// A main context, a scheduler on it, and a private bus (none where there is no `dbus-daemon`).
struct World {
    TestContext loop;
    platform::GlibScheduler scheduler{loop.get()};
    core::TaskScope scope;
    std::optional<fakes::PrivateBus> bus = fakes::PrivateBus::start();

    template <typename T> Outcome<T> wait(core::Task<T> task) {
        Outcome<T> outcome;
        run(scope, outcome, std::move(task));
        REQUIRE(loop.pump([&] { return outcome.done; }, std::chrono::seconds(5)));
        return outcome;
    }
};

} // namespace lunebar::testing
