#include "lunebar/core/error.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/platform/wayland/registry.hpp"

#include "test_context.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <sys/socket.h>
#include <unistd.h>

using namespace lunebar;
using namespace lunebar::platform::wayland;
using namespace std::chrono_literals;

namespace {

// Probes `display` to its end: the registry, or the reason it failed.
struct Probed {
    std::shared_ptr<Registry> registry;
    std::string failure;
    bool done = false;
};

void probe(core::TaskScope& scope, core::Scheduler& scheduler, wl_display* display,
           std::chrono::milliseconds timeout, Probed& out) {
    scope.spawn(
        [](std::stop_token stop, core::Scheduler* each, wl_display* connection,
           std::chrono::milliseconds limit, Probed* result) -> core::Task<void> {
            try {
                result->registry = co_await Registry::probe(*each, connection, stop, limit);
            } catch (const core::Error& error) {
                result->failure = error.what();
            }
            result->done = true;
        },
        &scheduler, display, timeout, &out);
}

} // namespace

TEST_CASE("globals are found by interface", "[platform][wayland]") {
    const Globals globals({{.name = 1, .interface = "wl_compositor", .version = 6},
                           {.name = 2, .interface = "wl_output", .version = 4}});
    CHECK(globals.has("wl_output"));
    CHECK_FALSE(globals.has("zwlr_layer_shell_v1"));
    REQUIRE(globals.find("wl_compositor"));
    CHECK(globals.find("wl_compositor")->version == 6);
    CHECK(globals.all().size() == 2);
    CHECK_FALSE(Globals().has("wl_compositor"));
}

TEST_CASE("the probe lists what the compositor announced", "[platform][wayland]") {
    if (std::getenv("WAYLAND_DISPLAY") == nullptr) {
        SKIP("no Wayland display");
    }
    testing::TestContext loop;
    platform::GlibScheduler scheduler(loop.get());
    wl_display* const display = wl_display_connect(nullptr);
    REQUIRE(display != nullptr);
    core::TaskScope scope;
    Probed probed;
    probe(scope, scheduler, display, Registry::kProbeTimeout, probed);
    REQUIRE(loop.pump([&] { return probed.done; }, 5s));
    REQUIRE(probed.registry);
    CHECK(probed.failure.empty());
    CHECK(probed.registry->globals().has("wl_compositor"));
    CHECK(probed.registry->globals().has("wl_output"));
    CHECK(probed.registry->proxy() != nullptr);
    probed.registry.reset();
    wl_display_disconnect(display);
}

TEST_CASE("a compositor that never answers is given up on", "[platform][wayland]") {
    int sockets[2];
    REQUIRE(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    testing::TestContext loop;
    platform::GlibScheduler scheduler(loop.get());
    wl_display* const display = wl_display_connect_to_fd(sockets[0]);
    REQUIRE(display != nullptr);
    core::TaskScope scope;
    Probed probed;
    probe(scope, scheduler, display, 50ms, probed);
    REQUIRE(loop.pump([&] { return probed.done; }, 5s));
    CHECK_FALSE(probed.registry);
    CHECK_THAT(probed.failure,
               Catch::Matchers::ContainsSubstring("didn't answer the registry probe in 50 ms"));
    wl_display_disconnect(display);
    close(sockets[1]);
}

TEST_CASE("a probe that is stopped ends with the stop", "[platform][wayland]") {
    int sockets[2];
    REQUIRE(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    testing::TestContext loop;
    platform::GlibScheduler scheduler(loop.get());
    wl_display* const display = wl_display_connect_to_fd(sockets[0]);
    REQUIRE(display != nullptr);
    Probed probed;
    {
        core::TaskScope scope;
        probe(scope, scheduler, display, Registry::kProbeTimeout, probed);
        loop.pump_for(20ms);
        CHECK_FALSE(probed.done);
    }
    CHECK_FALSE(probed.registry);
    wl_display_disconnect(display);
    close(sockets[1]);
}
