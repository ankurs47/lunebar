#include "lunebar/core/error.hpp"
#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/services/compositor/compositor.hpp"

#include "../../platform/tests/test_context.hpp"

#include <catch2/catch_test_macros.hpp>

#include <wayland-client-core.h>

using namespace lunebar;
using namespace lunebar::services;
using namespace lunebar::services::compositor;
using namespace std::chrono_literals;

namespace {

// Starts with `caps`, or fails with `failure`, and fills in `workspaces`.
class ScriptedBackend final : public Backend {
public:
    ScriptedBackend(std::string name, std::optional<Caps> caps,
                    std::vector<Workspace> workspaces = {})
        : name_(std::move(name)), caps_(caps), workspaces_(std::move(workspaces)) {}

    [[nodiscard]] std::string_view name() const noexcept override { return name_; }
    [[nodiscard]] core::Task<Caps> start(const Wayland& /*wayland*/, Items& items,
                                         std::stop_token /*stop*/) override {
        ++starts;
        if (!caps_) {
            throw core::Error::failed("no socket");
        }
        Lists lists;
        lists.workspaces = workspaces_;
        items.publish(std::move(lists));
        co_return *caps_;
    }
    void outputs_changed() override {}
    [[nodiscard]] std::expected<void, std::string> run(const Command& /*command*/) override {
        return {};
    }
    void stop() override {}

    int starts = 0;

private:
    std::string name_;
    std::optional<Caps> caps_;
    std::vector<Workspace> workspaces_;
};

struct Started {
    testing::TestContext loop;
    platform::GlibScheduler scheduler{loop.get()};
    wl_display* display = wl_display_connect(nullptr);
    core::TaskScope scope;
    bool done = false;

    ~Started() {
        scope.request_stop();
        if (display != nullptr) {
            wl_display_disconnect(display);
        }
    }

    void start(Compositor& compositor, std::string restrictions = "") {
        scope.spawn(
            [](std::stop_token stop, Compositor* each, core::Scheduler* run_on, wl_display* shown,
               std::string limits, bool* finished) -> core::Task<void> {
                co_await each->start(*run_on, shown, std::move(limits), stop);
                *finished = true;
            },
            &compositor, &scheduler, display, std::move(restrictions), &done);
        REQUIRE(loop.pump([&] { return done; }, 10s));
    }
};

} // namespace

TEST_CASE("the started backend's capabilities hold, less the restrictions", "[compositor]") {
    Started started;
    if (started.display == nullptr) {
        SKIP("no Wayland display");
    }
    Workspace first;
    first.id = "1";
    const auto backend = std::make_shared<ScriptedBackend>(
        "scripted", Caps({Cap::Workspaces, Cap::Windows}), std::vector<Workspace>{first});
    Compositor compositor(backend);
    int changes = 0;
    compositor.listen([&] { ++changes; });
    started.start(compositor, "-windows");
    CHECK(compositor.caps().has(Cap::Workspaces));
    CHECK_FALSE(compositor.caps().has(Cap::Windows));
    CHECK(compositor.workspaces().size() == 1);
    CHECK(changes >= 2);
}

TEST_CASE("a backend that fails to start gives way to the fallback", "[compositor]") {
    Started started;
    if (started.display == nullptr) {
        SKIP("no Wayland display");
    }
    const auto failing = std::make_shared<ScriptedBackend>("sway", std::nullopt);
    const auto generic = std::make_shared<ScriptedBackend>("generic", Caps({Cap::Workspaces}));
    Compositor compositor(failing, generic);
    started.start(compositor);
    CHECK(compositor.name() == "generic");
    CHECK(failing->starts == 1);
    CHECK(generic->starts == 1);
    CHECK(compositor.caps().has(Cap::Workspaces));
}

TEST_CASE("no capability holds when the fallback fails too", "[compositor]") {
    Started started;
    if (started.display == nullptr) {
        SKIP("no Wayland display");
    }
    const auto failing = std::make_shared<ScriptedBackend>("generic", std::nullopt);
    Compositor compositor(failing, failing);
    started.start(compositor);
    CHECK(failing->starts == 1);
    CHECK(compositor.caps() == Caps());
}
