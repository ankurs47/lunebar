#include "lunebar/core/error.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/platform/wayland/registry.hpp"
#include "lunebar/services/compositor/generic/generic.hpp"

#include "../../platform/tests/test_context.hpp"

#include <catch2/catch_test_macros.hpp>

#include <wayland-client-core.h>

using namespace lunebar;
using namespace lunebar::services;
using namespace lunebar::services::compositor;
using namespace lunebar::services::compositor::generic;
using namespace std::chrono_literals;

namespace {

struct Live {
    testing::TestContext loop;
    platform::GlibScheduler scheduler{loop.get()};
    wl_display* display = wl_display_connect(nullptr);
    core::TaskScope scope;
    std::shared_ptr<platform::wayland::Registry> registry;
    Items items;
    Generic generic{scheduler, [] { return Connectors(); }};
    std::optional<Caps> caps;
    bool done = false;

    ~Live() {
        scope.request_stop();
        generic.stop();
        registry.reset();
        if (display != nullptr) {
            wl_display_disconnect(display);
        }
    }

    void start() {
        scope.spawn(
            [](std::stop_token stop, Live* self) -> core::Task<void> {
                self->registry = co_await platform::wayland::Registry::probe(self->scheduler,
                                                                             self->display, stop);
                self->caps =
                    co_await self->generic.start(Wayland{self->registry.get()}, self->items, stop);
                self->done = true;
            },
            this);
        REQUIRE(loop.pump([&] { return done; }, 10s));
    }
};

} // namespace

// Headless Sway has the foreign-toplevel manager and a seat, and no clients: a first snapshot with
// no windows, and the capabilities its globals give.
TEST_CASE("the generic backend starts on a compositor with the protocols", "[generic]") {
    Live live;
    if (live.display == nullptr) {
        SKIP("no Wayland display");
    }
    live.start();
    REQUIRE(live.caps);
    CHECK(*live.caps == caps_from(live.registry->globals()));
    CHECK(live.items.lists().windows.empty());
}

TEST_CASE("a command for a window that isn't there is an error", "[generic]") {
    Live live;
    if (live.display == nullptr) {
        SKIP("no Wayland display");
    }
    live.start();
    CHECK(live.generic.run(Command::close_window("9")).error() == "no window 9");
    CHECK(live.generic.run(Command::focus_workspace("9")).error() == "no workspace 9");
}

TEST_CASE("stopping closes what was bound and starting again works", "[generic]") {
    Live live;
    if (live.display == nullptr) {
        SKIP("no Wayland display");
    }
    live.start();
    live.generic.stop();
    CHECK(live.generic.run(Command::close_window("9")).error() ==
          "the generic backend isn't running");
    live.done = false;
    live.start();
    CHECK(live.done);
}
