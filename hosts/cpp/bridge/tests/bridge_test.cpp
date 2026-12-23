#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/log.hpp"
#include "lunebar/engine/quickjs_engine.hpp"
#include "lunebar/platform/dbus/bus.hpp"
#include "lunebar/testing/fake_apps.hpp"
#include "lunebar/testing/fake_file_watcher.hpp"
#include "lunebar/testing/fake_http_client.hpp"
#include "lunebar/testing/fake_keyring.hpp"
#include "lunebar/testing/fake_process_executor.hpp"
#include "lunebar/testing/fake_scheduler.hpp"
#include "lunebar/testing/fake_secret_files.hpp"
#include "lunebar/testing/fake_socket_connector.hpp"
#include "lunebar/testing/fake_websocket_client.hpp"

#include "../src/time_handlers.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <climits>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace lunebar;
using namespace lunebar::bridge;
using namespace std::chrono_literals;
using contract::Value;

namespace {

constexpr contract::EmbeddedFile kFiles[] = {
    {"t/counts.js", "const token = __host.token();\n"
                    "__host.record(JSON.stringify(__host.handle_counts()));\n"
                    "__host.free(token);\n__host.free(token);\n__host.free(999);\n"
                    "__host.record(JSON.stringify(__host.handle_counts()));\n"},
    {"t/timeout.js",
     "__host.set_dispatch((id, kind, payload) => "
     "__host.record(`${id}:${kind}:${JSON.stringify(payload)}`));\n"
     "const handle = __host.timeout(10, false, 7);\n"
     "__host.record(`handle ${typeof handle} ${JSON.stringify(__host.handle_counts())}`);\n"},
    {"t/timeout_freed.js", "__host.set_dispatch((id, kind) => __host.record(`${id}:${kind}`));\n"
                           "__host.free(__host.timeout(10, false, 7));\n"},
    {"t/bad_timeout.js", "try { __host.timeout('soon', false, 7); } catch (e) {\n"
                         "  __host.record(`${e.name}: ${e.message}`);\n}\n"
                         "try { __host.timeout(5); } catch (e) { __host.record(e.name); }\n"},
    {"t/spawn.js",
     "__host.set_dispatch((id, kind, payload) => "
     "__host.record(`${kind}:${JSON.stringify(payload)}`));\n"
     "globalThis.child = __host.spawn(['prog', 'x'], {A: 'b'}, true, 4);\n"
     "__host.record(JSON.stringify(__host.handle_counts()));\n"
     "__host.write(child, 'hello\\n');\n"
     "try { __host.spawn([], {}, false, 5); } catch (e) { __host.record(e.name); }\n"
     "try { __host.write(9999, 'x'); } catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"
     "__host.spawn_detached(['sleep', '1']);\n"
     "try { __host.spawn_detached([]); } catch (e) { __host.record(e.name); }\n"},
    {"t/files.js", "__host.set_dispatch((id, kind, payload) => "
                   "__host.record(`${kind}:${JSON.stringify(payload)}`));\n"
                   "const token = __host.token();\n"
                   "__host.read_file(__host.info().env.READ_ME, null, token, 1);\n"
                   "__host.read_file('/no/such/file', null, token, 2);\n"
                   "__host.read_file('/', null, token, 3);\n"
                   "__host.read_file(__host.info().env.READ_ME, '.n', token, 4);\n"
                   "__host.read_file(__host.info().env.READ_ME, 'error(\"bad\")', token, 5);\n"
                   "__host.pick('.n + 1', '{\"n\":1}', token, 6);\n"},
    {"t/watch.js", "__host.set_dispatch((id, kind, payload) => "
                   "__host.record(`${kind}:${JSON.stringify(payload)}`));\n"
                   "globalThis.watch = __host.watch_file('/cfg/style.css', 1);\n"
                   "__host.record(JSON.stringify(__host.handle_counts()));\n"},
    {"t/socket.js", "__host.set_dispatch((id, kind, payload) => "
                    "__host.record(`${kind}:${JSON.stringify(payload)}`));\n"
                    "globalThis.sock = __host.socket('/run/x.sock', 1);\n"},
    {"t/socket_freed.js", "__host.set_dispatch((id, kind) => __host.record(kind));\n"
                          "__host.free(__host.socket('/run/x.sock', 1));\n"},
    {"t/socket_write.js", "__host.set_dispatch((id, kind) => __host.record(kind));\n"
                          "const sock = __host.socket('/run/x.sock', 1);\n"
                          "__host.write(sock, 'one\\n'); __host.write(sock, 'two\\n');\n"},
    {"t/socket_free_on_last_line.js", "globalThis.sock = __host.socket('/run/x.sock', 1);\n"
                                      "__host.set_dispatch((id, kind) => {\n"
                                      "  __host.record(kind);\n"
                                      "  if (kind === 'lines') __host.free(sock);\n"
                                      "});\n"},
    {"t/http.js",
     "__host.set_dispatch((id, kind, payload) => "
     "__host.record(`${kind}:${JSON.stringify(payload)}`));\n"
     "const token = __host.token();\n"
     "const ask = (extra) => ({ method: 'GET', url: 'http://x.test/a', headers: { 'X-A': '1' },\n"
     "  timeout: 2, ...extra });\n"
     "__host.http(ask({ body: 'hi' }), token, 1);\n"
     "__host.http(ask({ pick: '.n' }), token, 2);\n"
     "__host.http(ask({ timeout: 0 }), token, 3);\n"
     "__host.http(ask({ headers: 5 }), token, 4);\n"},
    {"t/secret.js", "__host.set_dispatch((id, kind, payload) => "
                    "__host.record(`${kind}:${JSON.stringify(payload)}`));\n"
                    "const token = __host.token();\n"
                    "__host.secret('gh_token', token, 1);\n"
                    "__host.secret('nothing', token, 2);\n"
                    "__host.secret('a/b', token, 3);\n"},
    {"t/secret_files.js", "__host.set_dispatch((id, kind, payload) => "
                          "__host.record(`${id}:${kind}:${JSON.stringify(payload)}`));\n"
                          "const token = __host.token();\n"
                          "__host.secret('filed', token, 1);\n"
                          "__host.secret('loose', token, 2);\n"},
    {"t/apps.js", "__host.set_dispatch((id, kind, payload) => "
                  "__host.record(`${id}:${kind}:${JSON.stringify(payload)}`));\n"
                  "const token = __host.token();\n"
                  "__host.app_lookup('Firefox', token, 1);\n"
                  "__host.app_lookup('nope', token, 2);\n"
                  "__host.app_launch('firefox', null);\n"
                  "__host.app_launch('firefox', 'new-window');\n"
                  "try { __host.app_launch('nope', null); } "
                  "catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"},
    {"t/websocket.js",
     "__host.set_dispatch((id, kind, payload) => "
     "__host.record(`${kind}:${JSON.stringify(payload)}`));\n"
     "globalThis.ws = __host.websocket('wss://x.test/s', { A: 'b' }, ['v1'], 4096, 'id', 1);\n"},
    {"t/websocket_write.js",
     "__host.set_dispatch((id, kind, payload) => "
     "__host.record(`${kind}:${JSON.stringify(payload)}`));\n"
     "globalThis.ws = __host.websocket('wss://x.test/s', {}, [], 4096, 'id', 1);\n"},
    {"t/websocket_send.js", "__host.write(globalThis.ws, 'hi');\n"},
    {"t/spawn_freed.js", "__host.set_dispatch((id, kind) => __host.record(kind));\n"
                         "__host.free(__host.spawn(['prog'], {}, false, 4));\n"},
    {"t/spawn_free_on_last_line.js", "globalThis.child = __host.spawn(['prog'], {}, false, 4);\n"
                                     "__host.set_dispatch((id, kind) => {\n"
                                     "  __host.record(kind);\n"
                                     "  if (kind === 'lines') __host.free(child);\n"
                                     "});\n"},
    {"t/idle.js",
     "__host.set_dispatch((id, kind, payload) => __host.record(`${id}:${kind}`));\n"
     "__host.idle('low', 1);\n__host.idle('before_draw', 2);\n"
     "__host.free(__host.idle('low', 3));\n"
     "try { __host.idle('soon', 4); } catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"},
    {"t/format_time.js",
     "__host.record(__host.format_time('%F %H:%M', 1_767_350_527_500_000, 'Asia/Kolkata'));\n"
     "try { __host.format_time('%Y', 0, 'Mars/Olympus'); } catch (e) {\n"
     "  __host.record(`${e.name}: ${e.message}`);\n}\n"
     "const resumes = __host.resumes(5);\n"
     "__host.record(JSON.stringify(__host.handle_counts()));\n__host.free(resumes);\n"},
    {"t/request.js", "__host.set_dispatch((id, kind, payload) => "
                     "__host.record(`${id}:${kind}:${JSON.stringify(payload)}`));\n"
                     "globalThis.owner = __host.token();\n"
                     "__host.slow(100, owner, 5);\n"
                     "__host.record(JSON.stringify(__host.handle_counts()));\n"},
    {"t/request_cancelled.js", "__host.set_dispatch((id, kind, payload) => "
                               "__host.record(`${id}:${kind}:${payload.name}`));\n"
                               "const owner = __host.token();\n"
                               "__host.slow(100, owner, 5);\n__host.free(owner);\n"},
    {"t/request_freed_owner.js", "__host.set_dispatch((id, kind, payload) => "
                                 "__host.record(`${id}:${kind}:${payload.name}`));\n"
                                 "const owner = __host.token();\n__host.free(owner);\n"
                                 "__host.slow(100, owner, 5);\n"},
    {"t/request_no_owner.js", "__host.set_dispatch((id, kind, payload) => "
                              "__host.record(`${id}:${kind}:${JSON.stringify(payload)}`));\n"
                              "__host.slow(20, 0, 5);\n"},
    {"t/request_fails.js", "__host.set_dispatch((id, kind, payload) => "
                           "__host.record(`${id}:${kind}:${JSON.stringify(payload)}`));\n"
                           "__host.fails(0, 5);\n"},
    {"t/request_args.js", "try { __host.slow('x', 0, 5); } catch (e) { __host.record(e.name); }\n"
                          "try { __host.slow(1); } catch (e) { __host.record(e.name); }\n"
                          "__host.record(JSON.stringify(__host.handle_counts()));\n"},
    {"t/subscription.js", "__host.set_dispatch((id, kind, payload) => "
                          "__host.record(`${id}:${kind}:${JSON.stringify(payload)}`));\n"
                          "globalThis.id = __host.stream(9);\n"},
    {"t/core.js", "const info = __host.info();\n"
                  "__host.record(`${info.version}|${info.config_dir}|${info.hostname}|"
                  "${info.env.HOME}|${info.test_file}|${info.display}`);\n"
                  "__host.print('to out');\n__host.print('to err', true);\n"
                  "__host.record(String(__host.file_exists('/')));\n"
                  "__host.record(String(__host.file_exists('/no/such/file')));\n"
                  "__host.record(String(__host.real_us()));\n"
                  "__host.record(String(__host.monotonic_us()));\n"
                  "__host.track_module('/a.js');\n__host.track_module('/a.js');\n"
                  "__host.log('warn', 'config', 'w', 'f.js', 3, 'careful');\n"
                  "try { __host.log('loud', 'config', null, null, 0, 'x'); }\n"
                  "catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"
                  "__host.exit(3);\n"},
    {"t/quit_early.js",
     "__host.quit();\n"
     "try { __host.token(); } catch (e) { __host.record(e.name); }\n"
     "try { __host.timeout(1, false, 3); } catch (e) { __host.record(e.name); }\n"
     "try { __host.slow(1, 0, 3); } catch (e) { __host.record(e.name); }\n"
     "try { __host.spawn_detached(['sleep', '1']); } catch (e) { __host.record(e.name); }\n"},
    {"t/sync_ended.js", "__host.set_dispatch((id, kind) => __host.record(`${id}:${kind}`));\n"
                        "__host.record(String(__host.instant(4)));\n"
                        "__host.record(JSON.stringify(__host.handle_counts()));\n"},
    {"t/nothing.js", "try { __host.nothing(4); } catch (e) { __host.record(e.name); }\n"
                     "__host.record(JSON.stringify(__host.handle_counts()));\n"},
    {"t/core_error.js",
     "__host.set_dispatch((id, kind, p) => __host.record(`${kind}:${p.name}:${p.message}`));\n"
     "__host.core_fails(0, 5);\n"},
    {"t/bad_callback.js",
     "try { __host.timeout(1, false, 'x'); } catch (e) { __host.record(e.message); }\n"},
    {"t/destructor_emits.js", "__host.set_dispatch(() => __host.record('delivered'));\n"
                              "__host.chatty(4);\n"},
    {"t/exit_huge.js", "__host.exit(2 ** 40);\n"},
    {"t/service_state.js", "__host.record(JSON.stringify(__host.service_state('gadget')));\n"
                           "try { __host.service_state('nope'); }\n"
                           "catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"},
    {"t/service_open.js", "__host.set_dispatch((id, kind, payload) => "
                          "__host.record(`${kind}:${JSON.stringify(payload)}`));\n"
                          "globalThis.open = __host.service_open('gadget', 1);\n"
                          "__host.record(JSON.stringify(__host.handle_counts()));\n"},
    {"t/service_open_freed.js", "__host.set_dispatch((id, kind) => __host.record(kind));\n"
                                "__host.free(__host.service_open('gadget', 1));\n"},
    {"t/service_feeds.js", "const lease = __host.service_acquire('gadget', 'live');\n"
                           "__host.record(JSON.stringify(__host.handle_counts()));\n"
                           "globalThis.free_lease = () => __host.free(lease);\n"
                           "try { __host.service_acquire('gadget', 'nope'); }\n"
                           "catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"
                           "try { __host.service_acquire('always', 'live'); }\n"
                           "catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"
                           "__host.service_touch('gadget', 'live');\n"},
    {"t/service_call.js",
     "__host.record(JSON.stringify(__host.service_call('gadget', 'echo', [1, 'x'])));\n"
     "try { __host.service_call('gadget', 'nope', []); }\n"
     "catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"
     "try { __host.service_write('gadget', null, null, 'level', 3); }\n"
     "catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"},
    {"t/service_acquire_after_quit.js",
     "__host.quit();\n"
     "try { __host.service_acquire('gadget', 'live'); }\n"
     "catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"},
    {"t/service_call_async.js", "__host.set_dispatch((id, kind, payload) => "
                                "__host.record(`${kind}:${JSON.stringify(payload)}`));\n"
                                "const token = __host.token();\n"
                                "__host.service_call_async('nope', 'echo', [], token, 1);\n"
                                "__host.service_call_async('gadget', 'nope', [], token, 2);\n"},
    {"t/service_configure.js", "__host.service_configure('gadget', { linger: 0 });\n"
                               "try { __host.service_configure('gadget', { lingers: 0 }); }\n"
                               "catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"
                               "try { __host.service_configure(null, { nope: {} }); }\n"
                               "catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"
                               "__host.service_configure(null, {});\n"
                               "__host.record(JSON.stringify(__host.caps().quit));\n"},
};

constexpr std::array<contract::services::FieldSpec, 2> kGadgetFields = {{
    {"name", contract::services::FieldKind::Constant, "", "", false},
    {"level", contract::services::FieldKind::Value, "", "live", true},
}};
constexpr contract::services::ServiceTable kGadgetTable = {"gadget", kGadgetFields, {}, {}};
constexpr contract::services::ServiceTable kAlwaysTable = {"always", {}, {}, {}};

/// A service of the registry's, for the `service_*` host functions to reach.
class Gadget final : public services::Service {
public:
    explicit Gadget(core::Scheduler& scheduler)
        : published_(services::Published::make_ready(kGadgetTable, {Value("g"), Value(1)})),
          feeds_(services::Feeds::make(scheduler, {"live"})) {
        feeds_->listen([this](std::string_view feed, bool running) {
            feed_log.push_back(std::format("{}={}", feed, running));
        });
    }

    [[nodiscard]] std::shared_ptr<services::Published> published() const override {
        return published_;
    }
    [[nodiscard]] std::shared_ptr<services::Feeds> feeds() const override { return feeds_; }
    Value call(std::string_view method, std::span<const Value> args) override {
        if (method != "echo") {
            return Service::call(method, args);
        }
        return Value::array(contract::ValueArray(args.begin(), args.end()));
    }

    std::vector<std::string> feed_log;

private:
    std::shared_ptr<services::Published> published_;
    std::shared_ptr<services::Feeds> feeds_;
};

/// Always on, with no feeds.
class Always final : public services::Service {
public:
    [[nodiscard]] std::shared_ptr<services::Published> published() const override {
        return published_;
    }

private:
    std::shared_ptr<services::Published> published_ =
        services::Published::make_ready(kAlwaysTable, {});
};

/// A request that waits `ms` on the scheduler, then answers `done`.
core::Task<Value> slow(core::Scheduler& scheduler, std::int64_t ms, std::stop_token stop) {
    co_await core::sleep_for(scheduler, std::chrono::milliseconds(ms), stop);
    co_return Value("done");
}

core::Task<Value> core_failing() {
    throw core::Error::invalid_argument("bad core input");
    co_return Value();
}

core::Task<Value> failing() {
    throw contract::HostError::invalid("no good");
    co_return Value();
}

struct Counted final : contract::Resource {
    explicit Counted(int& live) : live_(live) { ++live_; }
    ~Counted() override { --live_; }
    [[nodiscard]] std::string_view kind() const noexcept override { return "streams"; }
    int& live_;
};

/// Reports from its own destructor, as a widget's signal may while its handle is freed.
struct Chatty final : contract::Resource {
    explicit Chatty(contract::bindings::EventEmitter events) : events_(std::move(events)) {}
    ~Chatty() override { events_.emit("late", Value()); }
    [[nodiscard]] std::string_view kind() const noexcept override { return "chatty"; }
    contract::bindings::EventEmitter events_;
};

/// A file with known contents, for `read_file`.
std::string read_me_path() {
    const auto path = std::filesystem::temp_directory_path() / "lunebar-bridge-read-me.txt";
    std::ofstream(path) << R"({"n":41})";
    return path.string();
}

struct Fixture {
    // Before the scheduler: resources it still holds when the fixture goes count down on these.
    int live_streams = 0;
    int live_instant = 0;
    testing::FakeScheduler scheduler;
    testing::FakeProcessExecutor processes{scheduler};
    core::ThreadPool pool{1};
    testing::FakeFileWatcher watcher;
    testing::FakeSocketConnector sockets;
    testing::FakeHttpClient http;
    testing::FakeWebSocketClient websockets;
    testing::FakeKeyring keyring;
    testing::FakeSecretFiles secret_files;
    const std::shared_ptr<testing::FakeAppSource> shared_app_source =
        std::make_shared<testing::FakeAppSource>();
    testing::FakeAppSource& app_source = *shared_app_source;
    core::AppIndex apps{shared_app_source, pool, scheduler};
    testing::FakeAppLauncher launcher;
    services::Registry services;
    platform::dbus::Buses buses;
    std::ostringstream out;
    std::ostringstream err;
    std::vector<std::string> records;
    std::vector<int> exits;
    std::shared_ptr<Bridge> bridge;
    std::shared_ptr<Gadget> gadget = std::make_shared<Gadget>(scheduler);

    Fixture() {
        services.add({.name = "gadget",
                      .options = {},
                      .check = {},
                      .lingers = true,
                      .make = [this]() -> std::shared_ptr<services::Service> { return gadget; }});
        services.add_always_on(std::make_shared<Always>());
        bridge = Bridge::start(Options{
            .scheduler = scheduler,
            .processes = processes,
            .pool = pool,
            .watcher = watcher,
            .sockets = sockets,
            .http = http,
            .websockets = websockets,
            .keyring = &keyring,
            .secret_files = secret_files,
            .apps = apps,
            .launcher = launcher,
            .services = services,
            .buses = buses,
            .info = {.version = "1.2.3",
                     .config_dir = "/cfg",
                     .home_dir = "/home/x",
                     .hostname = "box",
                     .env = {{"HOME", "/home/x"}, {"READ_ME", read_me_path()}},
                     .test_file = std::nullopt,
                     .display = false},
            .files = kFiles,
            .make_engine =
                [](contract::EngineHost& host) { return engine::make_quickjs_engine(host); },
            .on_exit = [this](int code) { exits.push_back(code); },
            .register_functions =
                [this](Registrar& registrar) { register_test_functions(registrar); },
            .out = out,
            .err = err,
            .wall_clock = [] { return std::chrono::system_clock::time_point{} + 5s; },
        });
    }

    void register_test_functions(Registrar& registrar) {
        registrar.register_function("record", [this](std::span<const Value> raw) {
            records.push_back(contract::Args("record", raw).string(0));
            return Value();
        });
        registrar.register_request(
            "slow", [this](std::span<const Value> raw, std::stop_token stop) {
                return slow(scheduler, contract::Args("slow", raw).i64(0), std::move(stop));
            });
        registrar.register_request(
            "fails", [](std::span<const Value>, const std::stop_token&) { return failing(); });
        registrar.register_function("quit", [this](std::span<const Value>) {
            bridge->shutdown();
            return Value();
        });
        registrar.register_request(
            "core_fails",
            [](std::span<const Value>, const std::stop_token&) { return core_failing(); });
        registrar.register_subscription(
            "instant", [this](std::span<const Value>, contract::bindings::EventEmitter events) {
                events.emit("ended", Value());
                return std::make_unique<Counted>(live_instant);
            });
        registrar.register_subscription(
            "nothing", [](std::span<const Value>, contract::bindings::EventEmitter) {
                return std::unique_ptr<contract::Resource>();
            });
        registrar.register_subscription(
            "chatty", [](std::span<const Value>, contract::bindings::EventEmitter events) {
                return std::make_unique<Chatty>(std::move(events));
            });
        registrar.register_subscription(
            "stream", [this](std::span<const Value>, contract::bindings::EventEmitter events) {
                events.emit("data", Value(1));
                scheduler.post([events = std::make_shared<contract::bindings::EventEmitter>(
                                    std::move(events))] { events->emit("ended", Value("bye")); });
                return std::make_unique<Counted>(live_streams);
            });
    }

    void import_ok(std::string_view specifier) {
        const auto result = bridge->import(specifier);
        INFO((result ? std::string() : result.error().describe()));
        REQUIRE(result);
    }

    std::string counts() const {
        std::string text;
        for (const auto& [kind, count] : bridge->handles().counts()) {
            text += kind + "=" + std::to_string(count) + " ";
        }
        return text;
    }
};

} // namespace

TEST_CASE("a token is a handle that free removes, however often it is freed") {
    Fixture f;
    f.import_ok("lunebar:/t/counts.js");
    REQUIRE(f.records == std::vector<std::string>{R"({"tokens":1})", "{}"});
}

TEST_CASE("a timeout delivers ended once, last, and forgets its handle") {
    Fixture f;
    f.import_ok("lunebar:/t/timeout.js");
    CHECK(f.records == std::vector<std::string>{R"(handle number {"timers":1})"});
    f.scheduler.advance(9ms);
    CHECK(f.records.size() == 1);
    f.scheduler.advance(1ms);
    CHECK(f.records.back() == "7:ended:null");
    CHECK(f.counts().empty());
}

TEST_CASE("a freed timeout never fires") {
    Fixture f;
    f.import_ok("lunebar:/t/timeout_freed.js");
    CHECK(f.scheduler.pending_timers() == 0);
    f.scheduler.advance(1s);
    CHECK(f.records.empty());
}

namespace {

/// A child that records what it was written and whether it is still alive.
struct FakeChild final : core::ProcessStream {
    FakeChild(std::string& sink, bool& flag) : written(sink), alive(flag) { alive = true; }
    ~FakeChild() override { alive = false; }
    void terminate() override {}
    void kill() override {}
    void write(std::string_view text) override { written += text; }

    std::string& written;
    bool& alive;
};

struct ChildPlan {
    core::ProcessSpec spec;
    core::ProcessCallbacks callbacks;
    std::string written;
    bool alive = false;

    void install(Fixture& f) {
        f.processes.on_spawn([this](const core::ProcessSpec& seen, core::ProcessCallbacks cbs) {
            spec = seen;
            callbacks = std::move(cbs);
            return std::make_unique<FakeChild>(written, alive);
        });
    }
};

} // namespace

TEST_CASE("a spawned child's output, stderr and end reach JS in order, and the handle goes") {
    ChildPlan child; // before the fixture: what it still has queued calls back into the plan
    Fixture f;
    child.install(f);
    f.import_ok("lunebar:/t/spawn.js");
    CHECK(child.spec.argv == std::vector<std::string>{"prog", "x"});
    CHECK(child.spec.env == core::StringPairs{{"A", "b"}});
    CHECK(child.spec.stdin_pipe);
    CHECK(child.written == "hello\n");
    CHECK(f.processes.detached() == std::vector<std::vector<std::string>>{{"sleep", "1"}});
    CHECK(f.records == std::vector<std::string>{R"({"streams":1})", "TypeError",
                                                "Error: the stream is closed", "TypeError"});

    f.records.clear();
    child.callbacks.on_stdout("a\nb");
    child.callbacks.on_stderr("oops\n");
    child.callbacks.on_exit(3, std::nullopt);
    CHECK(f.records ==
          std::vector<std::string>{R"(lines:"a")", R"(lines:"b")",
                                   R"(ended:{"error":null,"status":3,"stderr":"oops"})"});
    f.scheduler.run_until_idle();
    CHECK(f.counts().empty());
    CHECK_FALSE(child.alive);
}

TEST_CASE("a child's stderr tail keeps whole lines from its last 4 KiB") {
    ChildPlan child;
    Fixture f;
    child.install(f);
    f.import_ok("lunebar:/t/spawn.js");
    f.records.clear();
    for (int i = 0; i < 1000; ++i) {
        child.callbacks.on_stderr(std::format("line {:04}\n", i));
    }
    child.callbacks.on_exit(1, "read failed");
    REQUIRE(f.records.size() == 1);
    CHECK_THAT(f.records[0],
               Catch::Matchers::StartsWith(R"(ended:{"error":"read failed","status":1,)"));
    // Whole lines only, the last ones: 4 KiB of 10-byte lines, `\n` written as two characters.
    CHECK_THAT(f.records[0], Catch::Matchers::ContainsSubstring(R"("stderr":"line )"));
    CHECK_THAT(f.records[0], Catch::Matchers::EndsWith(R"(line 0999"})"));
    CHECK_FALSE(f.records[0].contains("line 0000"));
    CHECK(f.records[0].size() < 5200);
    CHECK(f.records[0].size() > 4400);
}

TEST_CASE("a stderr tail does not depend on where GIO split its reads") {
    for (const bool together : {true, false}) {
        ChildPlan child;
        Fixture f;
        child.install(f);
        f.import_ok("lunebar:/t/spawn.js");
        f.records.clear();
        if (together) {
            child.callbacks.on_stderr("\noops\n");
        } else {
            child.callbacks.on_stderr("\n");
            child.callbacks.on_stderr("oops\n");
        }
        child.callbacks.on_exit(1, std::nullopt);
        CHECK(f.records ==
              std::vector<std::string>{R"(ended:{"error":null,"status":1,"stderr":"\noops"})"});
    }
}

TEST_CASE("a cut at the start of a line keeps that line") {
    ChildPlan child;
    Fixture f;
    child.install(f);
    f.import_ok("lunebar:/t/spawn.js");
    f.records.clear();
    constexpr std::size_t cap = 4096; // ProcessStream::kStderrKept
    // The kept 4096 bytes start exactly at the second long line: "old\n" goes, both others stay.
    const std::string first((cap / 2) - 1, 'a');  // plus the newline: cap / 2
    const std::string second((cap / 2) - 1, 'b'); // plus the newline: cap / 2
    child.callbacks.on_stderr("old\n" + first + "\n" + second + "\n");
    child.callbacks.on_exit(0, std::nullopt);
    REQUIRE(f.records.size() == 1);
    CHECK_THAT(f.records[0], Catch::Matchers::ContainsSubstring(first));
    CHECK_THAT(f.records[0], Catch::Matchers::ContainsSubstring(second));
    CHECK_FALSE(f.records[0].contains("old"));
}

TEST_CASE("freeing a stream from its last line stops the report") {
    ChildPlan child;
    Fixture f;
    child.install(f);
    f.import_ok("lunebar:/t/spawn_free_on_last_line.js");
    child.callbacks.on_stdout("tail");
    child.callbacks.on_exit(0, std::nullopt);
    CHECK(f.records == std::vector<std::string>{"lines"});
    f.scheduler.run_until_idle();
    CHECK(f.counts().empty());
}

TEST_CASE("read_file answers with the text, null for a missing file, and an error otherwise") {
    Fixture f;
    f.import_ok("lunebar:/t/files.js");
    while (f.records.size() < 6) {
        REQUIRE(f.scheduler.wait_and_drain(2s));
    }
    std::ranges::sort(f.records);
    CHECK_THAT(f.records[0],
               Catch::Matchers::StartsWith(
                   R"(err:{"name":"Error","message":"can't read /: Is a directory")"));
    CHECK_THAT(f.records[1],
               Catch::Matchers::StartsWith(R"(err:{"name":"PickError","message":"bad")"));
    CHECK(f.records[2] == R"(ok:"41")");
    CHECK(f.records[3] == R"(ok:"{\"n\":41}")");
    CHECK(f.records[4] == "ok:2");
    CHECK(f.records[5] == "ok:null");
    f.scheduler.run_until_idle();
    CHECK(f.counts() == "tokens=1 ");
}

TEST_CASE("a file watch reports changes until its handle is freed") {
    Fixture f;
    f.import_ok("lunebar:/t/watch.js");
    CHECK(f.records == std::vector<std::string>{R"({"watches":1})"});
    CHECK(f.watcher.watched() == std::vector<std::string>{"/cfg/style.css"});
    f.watcher.changed("/cfg/style.css");
    f.watcher.changed("/cfg/style.css");
    CHECK(f.records.size() == 3);
    CHECK(f.records.back() == "changed:null");
    f.bridge->shutdown();
    CHECK(f.watcher.watched().empty());
}

TEST_CASE("a fake file watcher skips a watch that a callback freed") {
    testing::FakeFileWatcher watcher;
    std::unique_ptr<core::FileWatch> second;
    int second_calls = 0;
    const auto first = watcher.watch("/p", [&] { second.reset(); });
    second = watcher.watch("/p", [&] { ++second_calls; });
    watcher.changed("/p");
    CHECK(second_calls == 0);
    CHECK(watcher.watched() == std::vector<std::string>{"/p"});
}

TEST_CASE("http sends the request and answers with the response and its pick", "[io]") {
    Fixture f;
    f.http.answer({.status = 200,
                   .reason = "OK",
                   .headers = {{"set-cookie", "a=1"}, {"set-cookie", "b=2"}, {"x-n", "3"}},
                   .body = R"({"n":41})"});
    f.import_ok("lunebar:/t/http.js");
    while (f.records.size() < 4) {
        REQUIRE(f.scheduler.wait_and_drain(2s));
    }
    std::ranges::sort(f.records);
    CHECK_THAT(f.records[0], Catch::Matchers::ContainsSubstring("headers is an object"));
    CHECK_THAT(f.records[1], Catch::Matchers::ContainsSubstring("no timeout"));
    CHECK(f.records[2] ==
          R"(ok:{"status":200,"reason":"OK","headers":{"set-cookie":"a=1, b=2","x-n":"3"},)"
          R"("text":"","picked":41})");
    CHECK(f.records[3] ==
          R"(ok:{"status":200,"reason":"OK","headers":{"set-cookie":"a=1, b=2","x-n":"3"},)"
          R"("text":"{\"n\":41}","picked":null})");
    REQUIRE(f.http.sent().size() == 2);
    const auto& first = f.http.sent().front();
    CHECK(first.method == "GET");
    CHECK(first.url == "http://x.test/a");
    CHECK(first.headers == core::StringPairs{{"X-A", "1"}});
    CHECK(first.timeout == 2000ms);
}

TEST_CASE("an http failure and a non-success pick are left whole", "[io]") {
    Fixture f;
    f.http.answer({.status = 500, .reason = "Oops", .headers = {}, .body = "not json"});
    f.import_ok("lunebar:/t/http.js");
    while (f.records.size() < 4) {
        REQUIRE(f.scheduler.wait_and_drain(2s));
    }
    std::ranges::sort(f.records);
    CHECK(f.records[2] ==
          R"(ok:{"status":500,"reason":"Oops","headers":{},"text":"not json","picked":null})");
}

TEST_CASE("an http failure rejects the call", "[io]") {
    Fixture f;
    f.http.fail(core::Error::failed("connection refused"));
    f.import_ok("lunebar:/t/http.js");
    while (f.records.size() < 4) {
        REQUIRE(f.scheduler.wait_and_drain(2s));
    }
    CHECK(std::ranges::count_if(f.records, [](const std::string& record) {
              return record.contains("connection refused");
          }) == 2);
}

TEST_CASE("secret answers from the keyring, null when unset, and refuses a bad name", "[io]") {
    Fixture f;
    f.keyring.set("gh_token", "s3cret");
    f.import_ok("lunebar:/t/secret.js");
    while (f.records.size() < 3) {
        REQUIRE(f.scheduler.wait_and_drain(2s));
    }
    std::ranges::sort(f.records);
    CHECK_THAT(f.records[0], Catch::Matchers::ContainsSubstring("secret: bad name"));
    CHECK(f.records[1] == R"(ok:"s3cret")");
    CHECK(f.records[2] == "ok:null");
}

TEST_CASE("secret falls back to a file without its last line break, and a refused file is an error",
          "[io]") {
    Fixture f;
    f.secret_files.set("/cfg/secrets/filed", "from-file\r\n\n");
    f.secret_files.refuse("/cfg/secrets/loose", "secret: /cfg/secrets/loose is readable by others");
    f.import_ok("lunebar:/t/secret_files.js");
    while (f.records.size() < 2) {
        REQUIRE(f.scheduler.wait_and_drain(2s));
    }
    std::ranges::sort(f.records);
    CHECK(f.records[0] == R"(1:ok:"from-file")");
    CHECK_THAT(f.records[1], Catch::Matchers::ContainsSubstring("is readable by others"));
}

TEST_CASE("app_lookup answers with the entry, or null; app_launch starts or fails", "[icons]") {
    Fixture f;
    f.app_source.set({{.id = "firefox",
                       .name = "Firefox",
                       .icon = "firefox",
                       .wm_class = std::nullopt,
                       .actions = {{"new-window", "New Window"}}}});
    f.launcher.known = {"firefox"};
    f.import_ok("lunebar:/t/apps.js");
    while (f.records.size() < 3) {
        REQUIRE(f.scheduler.wait_and_drain(2s));
    }
    std::ranges::sort(f.records);
    CHECK(f.records[0] == R"(1:ok:{"id":"firefox","name":"Firefox","icon":"firefox",)"
                          R"("actions":[{"id":"new-window","name":"New Window"}]})");
    CHECK(f.records[1] == "2:ok:null");
    CHECK(f.records[2] == "Error: no app 'nope'");
    CHECK(f.launcher.launched == std::vector<std::string>{"firefox", "firefox#new-window"});
}

TEST_CASE("a websocket reports ready, each message with its id, and its end", "[io]") {
    Fixture f;
    f.import_ok("lunebar:/t/websocket.js");
    REQUIRE(f.websockets.open().size() == 1);
    const auto opened = f.websockets.open().front();
    CHECK(opened.url == "wss://x.test/s");
    CHECK(opened.headers == core::StringPairs{{"A", "b"}});
    CHECK(opened.protocols == std::vector<std::string>{"v1"});
    CHECK(opened.max_message_bytes == 4096);
    f.websockets.ready();
    // Named as the Rust host and `handle_counts()` in JS name it.
    CHECK(f.counts() == "websockets=1 ");
    f.websockets.message(R"({"id": 7, "ok": true})");
    f.websockets.message(R"({"id": "abc"})");
    f.websockets.message("plain");
    f.websockets.end("closed with 1006");
    CHECK(f.records == std::vector<std::string>{
                           "ready:null",
                           R"(message:{"text":"{\"id\": 7, \"ok\": true}","id":7})",
                           R"(message:{"text":"{\"id\": \"abc\"}","id":"abc"})",
                           R"(message:{"text":"plain","id":null})",
                           R"(ended:{"error":"closed with 1006"})",
                       });
    f.scheduler.run_until_idle();
    CHECK(f.counts().empty());
}

TEST_CASE("a websocket sends what JS writes, and a failed open is forgotten", "[io]") {
    Fixture f;
    f.import_ok("lunebar:/t/websocket_write.js");
    f.websockets.ready();
    f.import_ok("lunebar:/t/websocket_send.js");
    CHECK(f.websockets.sent() == std::vector<std::string>{"hi"});
}

TEST_CASE("a websocket that fails to open is forgotten", "[io]") {
    Fixture f;
    f.import_ok("lunebar:/t/websocket_write.js");
    f.websockets.ready("handshake failed");
    CHECK_THAT(f.records.back(), Catch::Matchers::ContainsSubstring("handshake failed"));
    f.scheduler.run_until_idle();
    CHECK(f.counts().empty());
}

TEST_CASE("a socket reports ready, its lines, and its end", "[io]") {
    Fixture f;
    f.import_ok("lunebar:/t/socket.js");
    CHECK(f.sockets.open() == std::vector<std::string>{"/run/x.sock"});
    f.sockets.ready();
    f.sockets.data("one\ntw");
    f.sockets.data("o\nthree");
    f.sockets.end();
    CHECK(f.records == std::vector<std::string>{
                           "ready:null",
                           R"(lines:"one")",
                           R"(lines:"two")",
                           R"(lines:"three")",
                           R"(ended:{"error":null,"status":null,"stderr":""})",
                       });
    f.scheduler.run_until_idle();
    CHECK_FALSE(f.counts().contains("streams"));
}

TEST_CASE("a socket can be written to", "[io]") {
    Fixture f;
    f.import_ok("lunebar:/t/socket_write.js");
    CHECK(f.sockets.written() == "one\ntwo\n");
}

TEST_CASE("freeing a socket from its last line ends the report", "[io]") {
    Fixture f;
    f.import_ok("lunebar:/t/socket_free_on_last_line.js");
    f.sockets.ready();
    f.sockets.data("tail");
    f.sockets.end();
    CHECK(f.records == std::vector<std::string>{"ready", "lines"});
    f.scheduler.run_until_idle();
    CHECK(f.counts().empty());
}

TEST_CASE("a socket that cannot connect fails once and is forgotten", "[io]") {
    Fixture f;
    f.import_ok("lunebar:/t/socket.js");
    f.sockets.ready("No such file or directory");
    REQUIRE(f.records.size() == 1);
    CHECK_THAT(f.records[0], Catch::Matchers::StartsWith(
                                 R"(err:{"name":"Error","message":"No such file or directory")"));
    f.scheduler.run_until_idle();
    CHECK_FALSE(f.counts().contains("streams"));
}

TEST_CASE("freeing a socket closes it and it reports nothing", "[io]") {
    Fixture f;
    f.import_ok("lunebar:/t/socket_freed.js");
    CHECK(f.sockets.open().empty());
    CHECK(f.records.empty());
}

TEST_CASE("freeing a stream stops the child and it reports nothing") {
    ChildPlan child;
    Fixture f;
    child.install(f);
    f.import_ok("lunebar:/t/spawn_freed.js");
    CHECK_FALSE(child.alive);
    CHECK(f.records.empty());
    CHECK(f.counts().empty());
}

TEST_CASE("idle callbacks run by priority and a freed one never runs") {
    Fixture f;
    f.import_ok("lunebar:/t/idle.js");
    REQUIRE(f.records.size() == 1);
    CHECK(f.records[0] == "TypeError: idle: no priority 'soon'");
    f.scheduler.run_until_idle();
    CHECK(f.records.size() == 3);
    CHECK(f.records[1] == "2:ended");
    CHECK(f.records[2] == "1:ended");
    CHECK(f.counts().empty());
}

TEST_CASE("format_time formats in a zone, refuses an unknown one, and resumes is a handle") {
    Fixture f;
    f.import_ok("lunebar:/t/format_time.js");
    REQUIRE(f.records.size() == 3);
    CHECK(f.records[0] == "2026-01-02 16:12");
    CHECK(f.records[1] == "TypeError: unknown time zone 'Mars/Olympus'");
    CHECK(f.records[2] == R"({"dbus":1})");
    CHECK(f.counts().empty());
}

TEST_CASE("a call with wrong arguments throws at the call and registers nothing") {
    Fixture f;
    f.import_ok("lunebar:/t/bad_timeout.js");
    REQUIRE(f.records.size() == 2);
    CHECK_THAT(f.records[0], Catch::Matchers::StartsWith("TypeError"));
    CHECK(f.records[1] == "TypeError");
    CHECK(f.counts().empty());
}

TEST_CASE("a request answers ok once and its task handle is gone after") {
    Fixture f;
    f.import_ok("lunebar:/t/request.js");
    CHECK(f.records == std::vector<std::string>{R"({"tasks":1,"tokens":1})"});
    f.scheduler.advance(99ms);
    CHECK(f.records.size() == 1);
    f.scheduler.advance(1ms);
    CHECK(f.records.back() == R"(5:ok:"done")");
    CHECK(f.counts() == "tokens=1 ");
}

TEST_CASE("freeing the owner's token cancels the request, answered as AbortError") {
    Fixture f;
    f.import_ok("lunebar:/t/request_cancelled.js");
    f.scheduler.run_until_idle();
    CHECK(f.records == std::vector<std::string>{"5:err:AbortError"});
    CHECK(f.scheduler.pending_timers() == 0);
    CHECK(f.counts().empty());
}

TEST_CASE("a freed token counts as cancelled") {
    Fixture f;
    f.import_ok("lunebar:/t/request_freed_owner.js");
    f.scheduler.run_until_idle();
    CHECK(f.records == std::vector<std::string>{"5:err:AbortError"});
}

TEST_CASE("token 0 means no owner") {
    Fixture f;
    f.import_ok("lunebar:/t/request_no_owner.js");
    f.scheduler.advance(20ms);
    CHECK(f.records == std::vector<std::string>{R"(5:ok:"done")"});
}

TEST_CASE("a request that fails answers err with name, message and reason") {
    Fixture f;
    f.import_ok("lunebar:/t/request_fails.js");
    f.scheduler.run_until_idle();
    CHECK(f.records ==
          std::vector<std::string>{
              R"(5:err:{"name":"TypeError","message":"fails: no good","reason":"No good"})"});
}

TEST_CASE("a request with bad arguments throws and starts nothing") {
    Fixture f;
    f.import_ok("lunebar:/t/request_args.js");
    CHECK(f.records == std::vector<std::string>{"TypeError", "TypeError", "{}"});
}

TEST_CASE("a subscription returns its handle at once and ends last") {
    Fixture f;
    f.import_ok("lunebar:/t/subscription.js");
    CHECK(f.records == std::vector<std::string>{"9:data:1"});
    CHECK(f.counts() == "streams=1 ");
    f.scheduler.run_until_idle();
    CHECK(f.records.back() == R"(9:ended:"bye")");
    CHECK(f.live_streams == 0);
}

TEST_CASE("core functions report the runtime, print, and exit") {
    Fixture f;
    f.import_ok("lunebar:/t/core.js");
    REQUIRE(f.records.size() == 6);
    CHECK(f.records[0] == "1.2.3|/cfg|box|/home/x|null|false");
    CHECK(f.records[1] == "true");
    CHECK(f.records[2] == "false");
    CHECK(f.records[3] == "5000000");
    CHECK(f.records[4] == "0");
    CHECK(f.records[5] == "TypeError: log: no level 'loud'");
    CHECK(f.out.str() == "to out\n");
    CHECK(f.err.str() == "to err\n");
    CHECK(f.bridge->module_files() == std::vector<std::string>{"/cfg/init.js", "/a.js"});
    CHECK(f.exits == std::vector<int>{3});
}

TEST_CASE("an exit code too large for an int is clamped") {
    Fixture f;
    f.import_ok("lunebar:/t/exit_huge.js");
    CHECK(f.exits == std::vector<int>{INT_MAX});
}

TEST_CASE("shutdown frees every handle, drops in-flight requests and the runtime goes") {
    Fixture f;
    f.import_ok("lunebar:/t/request.js");
    f.import_ok("lunebar:/t/subscription.js");
    std::weak_ptr<Bridge> weak = f.bridge;
    f.bridge->shutdown();
    CHECK(f.bridge->handles().live_count() == 0);
    CHECK(f.live_streams == 0);
    f.bridge.reset();
    CHECK(weak.expired());
    f.scheduler.advance(1s);
}

TEST_CASE("timer delays are limited to what a timer keeps and round up when coarse") {
    CHECK(timer_delay(-5, false) == 0ms);
    CHECK(timer_delay(250, false) == 250ms);
    CHECK(timer_delay(250, true) == 1000ms);
    CHECK(timer_delay(2000, true) == 2000ms);
    CHECK(timer_delay(INT64_MAX, false) == kLongestTimer);
    CHECK(timer_delay(INT64_MAX, true) == kLongestTimer);
}

TEST_CASE("shutdown from JS defers the engine and refuses what JS opens after it") {
    Fixture f;
    f.import_ok("lunebar:/t/quit_early.js");
    CHECK(f.records == std::vector<std::string>{"Error", "Error", "Error", "Error"});
    CHECK(f.processes.detached().empty());
    CHECK(f.bridge->is_shut_down());
    f.bridge->shutdown();
    f.scheduler.run_until_idle();
    CHECK(f.bridge->handles().live_count() == 0);
    CHECK_FALSE(f.bridge->import("lunebar:/t/counts.js"));
    f.bridge->deliver({1, "late", Value()});
}

TEST_CASE("a bridge destroyed without shutdown frees its handles") {
    Fixture f;
    f.import_ok("lunebar:/t/subscription.js");
    f.import_ok("lunebar:/t/counts.js");
    REQUIRE(f.live_streams == 1);
    f.bridge.reset();
    CHECK(f.live_streams == 0);
}

TEST_CASE("a subscription that ends while it opens is not kept") {
    Fixture f;
    f.import_ok("lunebar:/t/sync_ended.js");
    f.scheduler.run_until_idle();
    CHECK(f.records == std::vector<std::string>{"4:ended", "1", "{}"});
    CHECK(f.live_instant == 0);
}

TEST_CASE("a subscription that opens nothing is an error") {
    Fixture f;
    f.import_ok("lunebar:/t/nothing.js");
    CHECK(f.records == std::vector<std::string>{"Error", "{}"});
}

TEST_CASE("a handle that reports while it is freed at shutdown reaches no JS") {
    Fixture f;
    f.import_ok("lunebar:/t/destructor_emits.js");
    f.bridge->shutdown();
    CHECK(f.records.empty());
}

TEST_CASE("a core error in a request answers err, and names the function when invalid") {
    Fixture f;
    f.import_ok("lunebar:/t/core_error.js");
    f.scheduler.run_until_idle();
    CHECK(f.records == std::vector<std::string>{"err:TypeError:core_fails: bad core input"});
}

TEST_CASE("a bad trailing id reports its real position") {
    Fixture f;
    f.import_ok("lunebar:/t/bad_callback.js");
    REQUIRE(f.records.size() == 1);
    CHECK_THAT(f.records[0], Catch::Matchers::ContainsSubstring("argument 3"));
}

namespace {
std::vector<std::string> logged;
// A log sink must not throw; running out of memory in a test is allowed to end it.
void capture(core::LogLevel level, // NOLINT(bugprone-exception-escape)
             std::string_view target, std::string_view message) noexcept {
    logged.push_back(std::format("{}|{}|{}", core::log_level_name(level), target, message));
}

/// Installs a log sink for one test and restores the previous one, however the test ends.
struct SinkGuard {
    explicit SinkGuard(core::LogSink sink) noexcept : previous_(core::set_log_sink(sink)) {}
    ~SinkGuard() { core::set_log_sink(previous_); }
    SinkGuard(const SinkGuard&) = delete;
    SinkGuard& operator=(const SinkGuard&) = delete;
    core::LogSink previous_;
};
} // namespace

TEST_CASE("console log reaches the log with its source, level and position") {
    logged.clear();
    const SinkGuard sink(capture);
    Fixture f;
    f.import_ok("lunebar:/t/core.js");
    CHECK(std::ranges::contains(logged, "WARN|config|w: f.js:3: careful"));
}

TEST_CASE("a service's state is its values and whether it is ready") {
    Fixture f;
    f.import_ok("lunebar:/t/service_state.js");
    CHECK(f.records == std::vector<std::string>{R"({"values":{"name":"g","level":1},"ready":true})",
                                                "TypeError: service_state: no service 'nope'"});
}

TEST_CASE("a service subscription reports each update until its handle is freed") {
    Fixture f;
    f.import_ok("lunebar:/t/service_open.js");
    CHECK(f.records == std::vector<std::string>{R"({"subscriptions":1})"});
    f.gadget->published()->publish({Value("g"), Value(2)});
    REQUIRE(f.records.size() == 2);
    CHECK(f.records[1] == R"(update:{"lists":[],"values":{"level":2}})");
    f.bridge->shutdown();
    CHECK(f.gadget->published()->subscriber_count() == 0);
    f.gadget->published()->publish({Value("g"), Value(3)});
    CHECK(f.records.size() == 2);
}

TEST_CASE("freeing a service subscription at once unsubscribes it") {
    Fixture f;
    f.import_ok("lunebar:/t/service_open_freed.js");
    CHECK(f.gadget->published()->subscriber_count() == 0);
    f.gadget->published()->publish({Value("g"), Value(2)});
    CHECK(f.records.empty());
}

TEST_CASE("a feed runs while its lease is held, and a touch runs it for a while") {
    Fixture f;
    CHECK(f.services.configure("gadget", Value::object({{"linger", Value(0)}})));
    f.import_ok("lunebar:/t/service_feeds.js");
    CHECK(f.records == std::vector<std::string>{R"({"leases":1})",
                                                "TypeError: service_acquire: no feed 'nope'",
                                                "TypeError: service_acquire: 'always' is always "
                                                "on; it has no feeds"});
    CHECK(f.gadget->feed_log == std::vector<std::string>{"live=true"});
    f.bridge->shutdown(); // the lease goes with the runtime; the touch keeps the feed a while
    CHECK(f.gadget->feeds()->running("live"));
    f.scheduler.advance(6s);
    CHECK_FALSE(f.gadget->feeds()->running("live"));
    CHECK(f.gadget->feed_log == std::vector<std::string>{"live=true", "live=false"});
}

TEST_CASE("a service call is answered, and a wrong one speaks to the config") {
    Fixture f;
    f.import_ok("lunebar:/t/service_call.js");
    REQUIRE(f.records.size() == 3);
    CHECK(f.records[0] == R"([1,"x"])");
    CHECK(f.records[1] == "TypeError: gadget: no method 'nope'");
    CHECK(f.records[2] == "TypeError: level isn't writable");
}

TEST_CASE("service options are checked for the whole config before any is applied") {
    Fixture f;
    f.gadget->published()->publish({Value("g"), Value(1)});
    f.import_ok("lunebar:/t/service_configure.js");
    REQUIRE(f.records.size() == 3);
    CHECK(f.records[0] == "TypeError: services.gadget.lingers: unknown option; options: linger");
    CHECK(f.records[1] == "TypeError: services.nope: no such service");
    CHECK(f.records[2] == "false");
}

TEST_CASE("caps are what the registry was told the backend can do") {
    Fixture f;
    f.services.set_caps(services::Caps().with(services::Cap::Quit));
    f.import_ok("lunebar:/t/service_configure.js");
    CHECK(f.records.back() == "true");
}

TEST_CASE("an unknown service is a bad argument, not a config error, but a failed call is the "
          "config's",
          "[bridge][service]") {
    Fixture f;
    f.import_ok("lunebar:/t/service_call_async.js");
    REQUIRE(f.records.size() == 2);
    CHECK_THAT(f.records[0], Catch::Matchers::ContainsSubstring("service_call_async: no service"));
    CHECK_THAT(f.records[1], Catch::Matchers::ContainsSubstring("gadget: no async method 'nope'"));
    CHECK_THAT(f.records[1], !Catch::Matchers::ContainsSubstring("service_call_async:"));
}

TEST_CASE("a lease cannot be taken once the runtime is shutting down", "[bridge][service]") {
    Fixture f;
    f.import_ok("lunebar:/t/service_acquire_after_quit.js");
    CHECK(f.records ==
          std::vector<std::string>{"Error: service_acquire: the runtime has shut down"});
    CHECK(f.gadget->feed_log.empty());
}
