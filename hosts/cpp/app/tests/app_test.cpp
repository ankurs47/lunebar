#include "lunebar/app/app.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/engine/quickjs_engine.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/testing/fake_apps.hpp"
#include "lunebar/testing/fake_file_watcher.hpp"
#include "lunebar/testing/fake_http_client.hpp"
#include "lunebar/testing/fake_process_executor.hpp"
#include "lunebar/testing/fake_scheduler.hpp"
#include "lunebar/testing/fake_secret_files.hpp"
#include "lunebar/testing/fake_socket_connector.hpp"
#include "lunebar/testing/fake_websocket_client.hpp"

#include <catch2/catch_test_macros.hpp>

#include <deque>
#include <sstream>
#include <string>
#include <vector>

using namespace lunebar;
using app::App;
using app::Role;
using bridge::Bridge;
using contract::Value;

namespace {

// What a config's boot.js does once it loads: it listens for the app's bars like `BarProvider`,
// places one bar per output when told the outputs, and builds a label for each `build`.
constexpr const char* kBars =
    "__host.set_dispatch((id, kind, payload) => {\n"
    "  __host.record(`${kind}:${JSON.stringify(payload)}`);\n"
    "  if (kind === 'outputs') __host.set_bars(payload.map(o => ({ key: `main@${o.connector}`,\n"
    "    output: o.connector, window: { name: 'main', height: 30 } })));\n"
    "  if (kind === 'build') __host.set_content(payload.key, __host.widget('label'));\n"
    "});\n"
    "__host.place_bars(1);\n";

struct Fixture : app::ConfigObserver {
    testing::FakeScheduler scheduler;
    testing::FakeProcessExecutor processes{scheduler};
    core::ThreadPool pool{1};
    testing::FakeFileWatcher watcher;
    testing::FakeSecretFiles secret_files;
    const std::shared_ptr<testing::FakeAppSource> app_source =
        std::make_shared<testing::FakeAppSource>();
    core::AppIndex apps{app_source, pool, scheduler};
    testing::FakeAppLauncher launcher;
    services::Registry services;
    platform::dbus::Buses buses;
    testing::FakeSocketConnector sockets;
    testing::FakeHttpClient http;
    testing::FakeWebSocketClient websockets;
    std::ostringstream out;
    std::ostringstream err;

    /// The boot.js of each runtime the app starts, in order; a runtime past the end has none.
    std::deque<std::string> boots;
    /// Kept for the engines' sake: modules borrow their source.
    std::deque<std::string> sources;
    std::deque<std::vector<contract::EmbeddedFile>> files;
    std::vector<std::string> records;
    std::vector<std::string> events;
    std::vector<std::weak_ptr<Bridge>> bridges;
    bool quit = false;
    bool fail_to_start = false;
    std::unique_ptr<App> app;

    void config_ran(bool notify_errors, const std::optional<std::string>& error) override {
        events.push_back(std::format("ran {} {}", notify_errors, error.value_or("-")));
    }
    void config_failed(const std::string& error) override { events.push_back("failed " + error); }
    void watch_config(std::span<const std::string> /*files*/) override {
        events.emplace_back("watch");
    }
    void reloaded(const std::expected<void, std::string>& result) override {
        events.push_back(result ? "reloaded" : "reloaded " + result.error());
    }

    std::shared_ptr<Bridge> make_bridge(std::move_only_function<void(bridge::Registrar&)> app_fns) {
        if (fail_to_start) {
            throw core::Error(core::ErrorKind::Failed, "no engine");
        }
        sources.push_back(boots.empty() ? "" : std::move(boots.front()));
        if (!boots.empty()) {
            boots.pop_front();
        }
        files.push_back({{"lunebar/runtime/boot.js", sources.back()}});
        auto bridge = Bridge::start(bridge::Options{
            .scheduler = scheduler,
            .processes = processes,
            .pool = pool,
            .watcher = watcher,
            .sockets = sockets,
            .http = http,
            .websockets = websockets,
            .keyring = nullptr,
            .secret_files = secret_files,
            .apps = apps,
            .launcher = launcher,
            .services = services,
            .buses = buses,
            .info = {},
            .files = files.back(),
            .make_engine =
                [](contract::EngineHost& host) { return engine::make_quickjs_engine(host); },
            .on_exit = [](int) {},
            .register_functions =
                [this, app_fns = std::move(app_fns)](bridge::Registrar& registrar) mutable {
                    app_fns(registrar);
                    registrar.register_function("record", [this](std::span<const Value> raw) {
                        records.push_back(contract::Args("record", raw).string(0));
                        return Value();
                    });
                    registrar.register_function("window_open", [this](std::span<const Value> raw) {
                        return Value(app->windows().find(
                                         contract::Args("window_open", raw).string(0)) != nullptr);
                    });
                },
            .out = out,
            .err = err,
        });
        bridges.push_back(bridge);
        return bridge;
    }

    Fixture() {
        app = std::make_unique<App>(App::Parts{
            .gtk_app = nullptr,
            .scheduler = scheduler,
            .make_bridge = [this](auto fns) { return make_bridge(std::move(fns)); },
            .observer = *this,
            .quit = [this] { quit = true; },
        });
    }

    ~Fixture() override {
        app.reset();
        scheduler.run_until_idle();
    }

    /// Everything JS recorded, joined, for a `contains` check.
    [[nodiscard]] bool recorded(std::string_view text) const {
        return std::ranges::any_of(records, [text](const auto& r) { return r.contains(text); });
    }
};

std::string loaded(const std::string& options = "{notify_errors: true, error: null}") {
    return "__host.config_loaded('init', " + options + ");\n";
}

} // namespace

TEST_CASE("the first runtime loads, places a bar per output and fills it", "[app]") {
    Fixture f;
    f.boots.push_back(std::string(kBars) + loaded());
    f.app->start_first_runtime();
    const auto runtime = f.app->active();
    REQUIRE(runtime);
    CHECK(f.app->role_of(*runtime) == Role::Active);
    CHECK(f.events == std::vector<std::string>{"watch", "ran true -", "reloaded"});
    // The listener answered on `place_bars`; the outputs came with it.
    CHECK(f.recorded("outputs:"));
    REQUIRE_FALSE(f.app->windows().empty());
    CHECK(f.recorded("build:"));
    CHECK(f.app->windows().wanting_content().empty());
    CHECK(runtime->bridge->handles().live_count() > 0);
}

TEST_CASE("a pending runtime may not touch the bars until it is accepted", "[app]") {
    Fixture f;
    f.boots.push_back(std::string(kBars) + loaded());
    f.app->start_first_runtime();
    const auto first = f.app->active();
    f.events.clear();
    f.records.clear();
    // The reload places no bars and reports its load only after trying.
    f.boots.emplace_back("__host.record(`reload=${__host.is_reload()}`);\n"
                         "__host.set_bars([]);\n__host.record('placed');\n");
    f.app->reload();
    CHECK(f.app->is_reloading());
    CHECK(f.recorded("reload=true"));
    CHECK_FALSE(f.app->windows().empty());
    CHECK(f.app->active() == first);
    CHECK(f.events.empty());
}

TEST_CASE("an accepted reload replaces the runtime and the old one is freed", "[app]") {
    Fixture f;
    f.boots.push_back(std::string(kBars) + loaded());
    f.app->start_first_runtime();
    auto first = f.app->active();
    f.events.clear();
    f.boots.push_back(std::string(kBars) + loaded("{notify_errors: false, error: null}"));
    f.app->reload();
    const auto second = f.app->active();
    CHECK(second != first);
    CHECK_FALSE(f.app->is_reloading());
    CHECK(f.app->role_of(*second) == Role::Active);
    CHECK(f.app->role_of(*first) == std::nullopt);
    CHECK(first->bridge->is_shut_down());
    CHECK(f.events == std::vector<std::string>{"ran false -", "watch", "reloaded"});
    // The new runtime filled the windows the old one's content left.
    CHECK(f.app->windows().wanting_content().empty());
    first.reset();
    f.scheduler.run_until_idle();
    CHECK(f.bridges[0].expired());
}

TEST_CASE("a rejected reload keeps the running runtime", "[app]") {
    Fixture f;
    f.boots.push_back(std::string(kBars) + loaded());
    f.app->start_first_runtime();
    const auto first = f.app->active();
    f.events.clear();
    f.boots.emplace_back("__host.config_failed('bad config');\n");
    f.app->reload();
    CHECK(f.app->active() == first);
    CHECK_FALSE(f.app->is_reloading());
    CHECK_FALSE(first->bridge->is_shut_down());
    CHECK(f.events == std::vector<std::string>{"failed bad config", "reloaded bad config"});
    f.scheduler.run_until_idle();
    CHECK(f.bridges[1].expired());
}

TEST_CASE("a boot.js that throws fails the load by the runtime's role", "[app]") {
    Fixture f;
    f.boots.emplace_back("throw new Error('boom');\n");
    f.app->start_first_runtime();
    REQUIRE(f.events.size() == 3);
    CHECK(f.events[0] == "watch");
    CHECK(f.events[1].starts_with("failed boot.js failed"));
    CHECK(f.events[2].starts_with("reloaded boot.js failed"));
    CHECK(f.app->active() != nullptr);

    f.events.clear();
    f.boots.emplace_back("throw new Error('again');\n");
    f.app->reload();
    REQUIRE(f.events.size() == 2);
    CHECK(f.events[0].starts_with("failed boot.js failed"));
    CHECK_FALSE(f.app->is_reloading());
}

TEST_CASE("a boot.js that throws after it reported its load reports nothing more", "[app]") {
    Fixture f;
    f.boots.push_back(std::string(kBars) + loaded());
    f.app->start_first_runtime();
    f.events.clear();
    f.boots.push_back(std::string(kBars) + loaded() + "throw new Error('late');\n");
    f.app->reload();
    // The reload was accepted before boot.js threw: it is the active runtime now, and its load
    // is not reported failed after it was reported done.
    CHECK(f.events == std::vector<std::string>{"ran true -", "watch", "reloaded"});
    CHECK_FALSE(f.app->is_reloading());
}

TEST_CASE("destroying the app shuts its runtimes down", "[app]") {
    Fixture f;
    f.boots.push_back(std::string(kBars) + loaded());
    f.app->start_first_runtime();
    const auto bridge = f.app->active()->bridge;
    f.app.reset();
    CHECK(bridge->is_shut_down());
}

TEST_CASE("nothing reloads before the first runtime, and a runtime that cannot start quits",
          "[app]") {
    Fixture f;
    f.app->reload();
    CHECK(f.bridges.empty());
    f.fail_to_start = true;
    f.app->start_first_runtime();
    CHECK(f.quit);
    CHECK(f.app->active() == nullptr);
    REQUIRE(f.events.size() == 1);
    CHECK(f.events[0].starts_with("reloaded can't start the JS runtime"));
}

TEST_CASE("a bar that is no longer placed is unbuilt, and styles wait for their runtime", "[app]") {
    Fixture f;
    f.boots.push_back(std::string(kBars) + "__host.set_styles({theme: 'x', base_style: false});\n" +
                      loaded() + "__host.set_bars([]);\n");
    f.app->start_first_runtime();
    CHECK(f.app->windows().empty());
    CHECK(f.recorded("unbuild:"));
    CHECK(f.app->active()->styles->theme == "x");
    CHECK_FALSE(f.app->active()->styles->base_style);
}

TEST_CASE("a bar's content is told to go while its window is still there", "[app]") {
    Fixture f;
    f.boots.emplace_back(
        "__host.set_dispatch((id, kind, payload) => {\n"
        "  if (kind === 'outputs') __host.set_bars(payload.map(o => ({ key: "
        "`main@${o.connector}`,\n"
        "    output: o.connector, window: { name: 'main', height: 30 } })));\n"
        "  if (kind === 'build') __host.set_content(payload.key, __host.widget('label'));\n"
        "  if (kind === 'unbuild') __host.record(`open=${__host.window_open(payload.key)}`);\n"
        "});\n__host.place_bars(1);\n" +
        loaded());
    f.app->start_first_runtime();
    REQUIRE_FALSE(f.app->windows().empty());
    f.app->place({});
    CHECK(f.app->windows().empty());
    REQUIRE_FALSE(f.records.empty());
    CHECK(f.records.back() == "open=true");
}

TEST_CASE("a freed place_bars stops the app telling the runtime", "[app]") {
    Fixture f;
    f.boots.push_back(std::string(kBars) + loaded());
    f.app->start_first_runtime();
    const auto runtime = f.app->active();
    REQUIRE(runtime->bars);
    runtime->bridge->handles().clear();
    CHECK_FALSE(runtime->bars);
}

TEST_CASE("hiding a bar tells the runtime, and showing it again does too", "[app]") {
    Fixture f;
    f.boots.emplace_back("__host.set_dispatch((id, kind, payload) => {\n"
                         "  if (kind === 'outputs') __host.set_bars(payload.map(o => ({ key: "
                         "`main@${o.connector}`,\n"
                         "    output: o.connector, window: { name: 'main', height: 30 } })));\n"
                         "  if (kind === 'hidden') __host.record(`hidden=${payload.join(',')}`);\n"
                         "});\n__host.place_bars(1);\n" +
                         loaded());
    f.app->start_first_runtime();
    const auto windows = f.app->windows().open_windows();
    REQUIRE_FALSE(windows.empty());
    const auto key = windows.front().key;
    REQUIRE(f.app->hide_bars(core::HideAction::Hide, "main", std::nullopt));
    CHECK(f.records.back() == "hidden=" + key);
    REQUIRE(f.app->hide_bars(core::HideAction::Show, std::nullopt, std::nullopt));
    CHECK(f.records.back() == "hidden=");
    const auto none = f.app->hide_bars(core::HideAction::Hide, "top", std::nullopt);
    REQUIRE_FALSE(none);
    CHECK(none.error() == "no bar named 'top'; bars: main");
}
