#include "lunebar/app/app.hpp"
#include "lunebar/app/commands.hpp"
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
#include <set>
#include <sstream>
#include <string>
#include <unistd.h>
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
    /// The outputs the compositor says show a fullscreen window.
    std::set<std::string> fullscreen;
    /// Told when a load finishes, as the embedder does; none for a test of the app alone.
    app::Commands* commands = nullptr;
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
        if (commands != nullptr) {
            commands->reloaded(result);
        }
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
            .fullscreen_outputs = [this] { return fullscreen; },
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

namespace {

struct Asked {
    std::optional<app::ipc::Reply> reply;
    bool cancelled = false;
};

struct Commanded {
    Fixture f;
    app::Commands commands;
    core::TaskScope scope;

    Commanded()
        : commands(f.scheduler, *f.app,
                   {.version = "1.2.3",
                    .config_dir = "/c",
                    .socket = "/s",
                    .log_level = "info",
                    .backend = [] { return std::string("sway"); },
                    .caps = [] { return std::vector<std::string>{"blur", "workspaces"}; },
                    .services =
                        [] {
                            return Value(contract::ValueArray{
                                contract::ValueObject{{"name", Value("clock")}}});
                        }}) {
        f.commands = &commands;
    }

    std::shared_ptr<Asked> ask(std::string command, app::ipc::Json args = app::ipc::Json::array(),
                               app::ipc::Json options = app::ipc::Json::object()) {
        auto asked = std::make_shared<Asked>();
        auto request = app::ipc::Request::of(std::move(command), std::move(args));
        request.options = std::move(options);
        scope.spawn(
            [](std::stop_token stop, app::Commands* commands, app::ipc::Request request,
               std::shared_ptr<Asked> out) -> core::Task<void> {
                try {
                    out->reply = co_await commands->answer(std::move(request), stop);
                } catch (const core::Error&) {
                    out->cancelled = true;
                }
            },
            &commands, std::move(request), asked);
        f.scheduler.run_until_idle();
        return asked;
    }
};

} // namespace

TEST_CASE("an unknown command is refused by name", "[app][commands]") {
    Commanded c;
    const auto asked = c.ask("frobnicate");
    REQUIRE(asked->reply);
    CHECK(asked->reply->error() == "unknown command 'frobnicate'");
}

TEST_CASE("info tells what the bar runs on", "[app][commands]") {
    Commanded c;
    const auto asked = c.ask("info");
    REQUIRE(asked->reply);
    const auto info = **asked->reply;
    CHECK(info["version"] == "1.2.3");
    CHECK(info["pid"] == getpid());
    CHECK(info["uptime_s"] == 0);
    CHECK(info["config_dir"] == "/c");
    CHECK(info["socket"] == "/s");
    CHECK(info["backend"] == "sway");
    CHECK(info["caps"] == app::ipc::Json::array({"blur", "workspaces"}));
    CHECK(info["log_level"] == "info");
}

TEST_CASE("quit sets the flag the embedder quits on", "[app][commands]") {
    Commanded c;
    CHECK_FALSE(c.commands.quitting());
    const auto asked = c.ask("quit");
    REQUIRE(asked->reply);
    CHECK(**asked->reply == app::ipc::Json());
    CHECK(c.commands.quitting());
}

TEST_CASE("services are what the registry describes", "[app][commands]") {
    Commanded c;
    const auto asked = c.ask("services");
    REQUIRE(asked->reply);
    CHECK(**asked->reply == app::ipc::Json::parse(R"([{"name":"clock"}])"));
}

TEST_CASE("outputs list their bars and whether they show", "[app][commands]") {
    Commanded c;
    c.f.boots.push_back(std::string(kBars) + loaded());
    c.f.app->start_first_runtime();
    const auto shown = c.ask("outputs");
    REQUIRE(shown->reply);
    const auto& outputs = **shown->reply;
    REQUIRE(outputs.is_array());
    REQUIRE_FALSE(outputs.empty());
    CHECK(outputs[0]["bars"][0] == app::ipc::Json::parse(R"({"name":"main","visible":true})"));
    REQUIRE(c.ask("bar", {"hide", "main"})->reply->has_value());
    CHECK((**c.ask("outputs")->reply)[0]["bars"][0]["visible"] == false);
}

TEST_CASE("bar refuses what is no action or no bar", "[app][commands]") {
    Commanded c;
    c.f.boots.push_back(std::string(kBars) + loaded());
    c.f.app->start_first_runtime();
    CHECK(c.ask("bar", {"vanish"})->reply->error() == "bar: show, hide or toggle");
    CHECK(c.ask("bar", {"hide", "top"})->reply->error() == "no bar named 'top'; bars: main");
    CHECK(c.ask("bar", {"hide", 3})->reply->error() == "bar: not a word");
    CHECK(c.ask("bar", {"hide"}, {{"output", 4}})->reply->error() ==
          "bar: --output is a connector name");
}

TEST_CASE("call lists the handlers, and refuses a name nobody took", "[app][commands]") {
    Commanded c;
    CHECK(c.ask("call")->reply->error() == "no config is running");
    c.f.boots.push_back(std::string(kBars) + loaded());
    c.f.app->start_first_runtime();
    CHECK(**c.ask("call")->reply == app::ipc::Json::array());
    CHECK(c.ask("call", {3})->reply->error() == "call: the handler's name is a string");
    CHECK(c.ask("call", {"vpn"})->reply->error().contains("no handler named 'vpn'"));
    CHECK(c.ask("open", {"clock"})->reply->error() ==
          "'open' has no answer in this config's runtime");
}

TEST_CASE("reload answers once the load finished", "[app][commands]") {
    Commanded c;
    c.f.boots.push_back(std::string(kBars) + loaded());
    c.f.app->start_first_runtime();
    // The second config never reports, so the load is still going until it is told.
    c.f.boots.emplace_back(kBars);
    const auto asked = c.ask("reload");
    CHECK_FALSE(asked->reply);
    c.commands.reloaded({});
    c.f.scheduler.run_until_idle();
    REQUIRE(asked->reply);
    CHECK(asked->reply->has_value());
    const auto failed = c.ask("reload");
    c.commands.reloaded(std::unexpected(std::string("init.js: SyntaxError")));
    c.f.scheduler.run_until_idle();
    REQUIRE(failed->reply);
    CHECK(failed->reply->error() == "init.js: SyntaxError");
}

TEST_CASE("a command that needs the config waits for a reload in progress", "[app][commands]") {
    Commanded c;
    c.f.boots.push_back(std::string(kBars) + loaded());
    c.f.app->start_first_runtime();
    // The second boot never reports: the reload stays in progress.
    c.f.boots.emplace_back(kBars);
    c.f.app->reload();
    REQUIRE(c.f.app->is_reloading());
    const auto asked = c.ask("bar", {"hide"});
    CHECK_FALSE(asked->reply);
    c.commands.reloaded({});
    c.f.scheduler.run_until_idle();
    REQUIRE(asked->reply);
}

TEST_CASE("a cancelled command stops waiting for a reload", "[app][commands]") {
    Commanded c;
    c.f.boots.push_back(std::string(kBars) + loaded());
    c.f.app->start_first_runtime();
    c.f.boots.emplace_back(kBars);
    c.f.app->reload();
    const auto asked = c.ask("reload");
    c.scope.request_stop();
    c.f.scheduler.run_until_idle();
    CHECK(asked->cancelled);
    c.commands.reloaded({});
}

TEST_CASE("a bar that hides on fullscreen is hidden while its output shows one", "[app]") {
    Fixture f;
    f.boots.emplace_back(
        "__host.set_dispatch((id, kind, payload) => {\n"
        "  if (kind === 'outputs') __host.set_bars(payload.map(o => ({ key: "
        "`main@${o.connector}`,\n"
        "    output: o.connector, window: { name: 'main', height: 30, hide_on_fullscreen: true } "
        "})));\n"
        "  if (kind === 'hidden') __host.record(`hidden=${payload.join(',')}`);\n"
        "});\n__host.place_bars(1);\n" +
        loaded());
    f.app->start_first_runtime();
    const auto windows = f.app->windows().open_windows();
    REQUIRE_FALSE(windows.empty());
    f.fullscreen = {windows.front().output};
    f.app->show_bars();
    CHECK(f.records.back() == "hidden=" + windows.front().key);
    f.fullscreen.clear();
    f.app->show_bars();
    CHECK(f.records.back() == "hidden=");
}

TEST_CASE("a reload that finishes on the spot is answered", "[app][commands]") {
    Commanded c;
    c.f.boots.push_back(std::string(kBars) + loaded());
    c.f.app->start_first_runtime();
    c.f.boots.push_back(std::string(kBars) + loaded());
    const auto asked = c.ask("reload");
    REQUIRE(asked->reply);
    CHECK(asked->reply->has_value());
}
