#include "lunebar/contract/generated/host_bindings.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/engine/bytecode.hpp"
#include "lunebar/engine/quickjs_engine.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <quickjs.h>

#include <algorithm>
#include <chrono>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace lunebar::contract;
using namespace lunebar::engine;
using namespace std::chrono_literals;

namespace {

constexpr EmbeddedFile kFiles[] = {
    {"t/main.js", "import { twice } from './lib.js';\n"
                  "__host.set_dispatch((id, kind, payload) => "
                  "__host.record(`${id}:${kind}:${JSON.stringify(payload)}`));\n"
                  "__host.record(String(twice(21)));\n"
                  "Promise.resolve().then(() => __host.record('job'));\n"},
    {"t/lib.js", "export const twice = (x) => x * 2;\n"},
    {"t/throws.js", "\n\nthrow new RangeError('bad');\n"},
    {"t/syntax.js", "export const = ;\n"},
    {"t/reenter.js", "__host.set_dispatch((id) => __host.record(`cb ${id}`));\n"
                     "__host.emit(7);\n__host.record('after');\n"},
    {"t/reject.js", "Promise.reject(new Error('lost'));\n"
                    "const caught = Promise.reject(new Error('kept'));\ncaught.catch(() => {});\n"},
    {"t/reject_getter.js", "Promise.reject({ get message() { Promise.reject(new Error('inner')); "
                           "return 'outer'; } });\n"},
    {"t/spin.js", "__host.set_dispatch(() => { for (;;) {} });\n"},
    {"t/values.js",
     "__host.record(JSON.stringify(__host.echo({ a: [1, 2.5, 'x', null, true] })));\n"},
    {"t/json.js", "const v = __host.json('{\"a\":[1,\"x\"],\"b\":true}');\n"
                  "__host.record(`${typeof v}:${v.a[0]}:${v.a[1]}:${v.b}`);\n"},
    {"t/cycle.js",
     "const a = {}; a.self = a;\n"
     "try { __host.echo(a); } catch (e) { __host.record(`${e.name}: ${e.message}`); }\n"},
    {"t/callback_throws.js", "__host.set_dispatch(() => { throw new TypeError('nope'); });\n"},
    {"t/job_throws.js", "queueMicrotask(() => { throw new Error('in a job'); });\n"},
    {"t/unusual.js",
     "const attempt = (v) => { try { __host.echo(v); return 'ok'; } "
     "catch (e) { return `${e.name}: ${e.message}`; } };\n"
     "__host.record(attempt(() => 1));\n__host.record(attempt(Symbol('s')));\n"
     "__host.record(attempt(10n));\n"
     "__host.record(JSON.stringify([__host.echo(undefined), __host.echo(2 ** 40), "
     "__host.echo(3.0), __host.echo(-7), __host.echo('é€😀')]));\n"
     "__host.record(JSON.stringify(__host.echo({ b: 1, 2: 'two', a: 2, 1: 'one' })));\n"
     "__host.record(JSON.stringify(__host.echo(new Map([[1, 2]]))));\n"},
    {"t/errors.js",
     "for (const f of ['fail_invalid', 'fail_usage', 'fail_failed', 'fail_cancelled', "
     "'fail_core']) {\n"
     "  try { __host[f](); } catch (e) { __host.record(`${e.name}|${e.message}|${e instanceof "
     "TypeError}`); }\n"
     "}\n"
     "try { __host.need_string(null); } catch (e) { __host.record(`${e.name}|${e.message}`); }\n"},
    {"t/weak.js", "let box = { n: 1 };\nglobalThis.ref = new WeakRef(box);\nbox = null;\n"
                  "__host.gc();\n__host.record(String(ref.deref() === undefined));\n"},
    {"t/dispatch_type.js",
     "try { __host.set_dispatch(1); } catch (e) { __host.record(e.name); }\n"},
    {"t/recurse.js", "const down = (n) => down(n + 1) + 1;\n"
                     "try { down(0); } catch (e) { __host.record(`${e.name}`); }\n"
                     "__host.record('still running');\n"},
    {"t/spin_import.js", "try { for (;;) {} } catch (e) { __host.record('caught'); }\n"},
    {"t/quit.js", "__host.set_dispatch((id) => { __host.record(`start ${id}`); __host.quit(); "
                  "__host.record(`end ${id}`); });\n"},
    {"t/replace_dispatch.js", "__host.set_dispatch(function first() {\n"
                              "  __host.set_dispatch(() => {});\n"
                              "  __host.gc();\n"
                              "  __host.record('survived');\n"
                              "});\n"},
    {"t/proto.js",
     "const back = __host.echo(JSON.parse('{\"__proto__\": 1, \"a\": 2}'));\n"
     "__host.record(`${Object.keys(back)}|${Object.getPrototypeOf(back) === Object.prototype}`);\n"
     "try { __host.bad_json(); } catch (e) { __host.record(e.name); }\n"
     "try { __host.bad_json(); } catch (e) { __host.record(e.name); }\n"},
    {"t/late_reject.js", "await 0;\nthrow new RangeError('late');\n"},
};

struct Fixture {
    std::vector<std::string> records;
    std::vector<std::pair<Uncaught, JsError>> uncaught;
    std::unique_ptr<EngineHost> host;
    std::unique_ptr<Engine> engine;

    explicit Fixture(EngineOptions options = {}, std::span<const EmbeddedFile> files = kFiles) {
        host =
            std::make_unique<EngineHost>(ModuleLoader(files), [this](Uncaught what, JsError error) {
                uncaught.emplace_back(what, std::move(error));
            });
        host->add_with_args("record", [this](const Args& args) {
            records.push_back(args.string(0));
            return Value();
        });
        host->add_with_args("echo", [](const Args& args) { return args.get(0); });
        host->add_with_args("json", [](const Args& args) { return Value::json(args.string(0)); });
        // Like a GTK signal during a host call: delivered while JS runs, so it's queued.
        host->add_with_args("emit", [this](const Args& args) {
            REQUIRE(host->is_running());
            host->queue({args.u32(0), "event", Value()});
            return Value();
        });
        host->add_with_args("fail_invalid",
                            [](const Args&) -> Value { throw HostError::invalid("bad input"); });
        host->add_with_args("fail_usage",
                            [](const Args&) -> Value { throw HostError::usage("misused"); });
        host->add_with_args("fail_failed",
                            [](const Args&) -> Value { throw HostError::failed("broke"); });
        host->add_with_args("fail_cancelled",
                            [](const Args&) -> Value { throw HostError::cancelled(); });
        host->add_with_args("fail_core", [](const Args&) -> Value {
            throw lunebar::core::Error::timed_out("too slow");
        });
        // JS ending its own runtime (a config that exits): the engine itself goes after the entry.
        host->add_with_args("quit", [this](const Args&) {
            engine->shutdown();
            return Value();
        });
        host->add_with_args(
            "bad_json", [](const Args&) { return Value::object({{"a", Value::json("{bad")}}); });
        host->add_with_args("need_string", [](const Args& args) { return Value(args.string(0)); });
        engine = make_quickjs_engine(*host, options);
    }

    void import_ok(std::string_view specifier) {
        const auto result = engine->import(specifier);
        INFO((result ? std::string() : result.error().describe()));
        REQUIRE(result);
    }
};

} // namespace

TEST_CASE("imports run modules and their jobs", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/main.js");
    REQUIRE(f.records == std::vector<std::string>{"42", "job"});
}

TEST_CASE("dispatch calls the saved function with plain values", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/main.js");
    f.engine->dispatch({3, "ok", Value::object({{"n", Value(1)}})});
    REQUIRE(f.records.back() == R"(3:ok:{"n":1})");
}

TEST_CASE("a module that throws is an error at its line", "[engine]") {
    Fixture f;
    const auto result = f.engine->import("lunebar:/t/throws.js");
    REQUIRE_FALSE(result);
    REQUIRE(result.error().name == "RangeError");
    REQUIRE(result.error().message == "bad");
    REQUIRE(result.error().file == "lunebar:/t/throws.js");
    REQUIRE(result.error().line == 3);
    // Reported once, as the error, not again as a rejection.
    REQUIRE(f.uncaught.empty());
}

TEST_CASE("a module with a syntax error is an import error", "[engine]") {
    Fixture f;
    const auto result = f.engine->import("lunebar:/t/syntax.js");
    REQUIRE_FALSE(result);
    REQUIRE(result.error().name == "SyntaxError");
    REQUIRE_FALSE(f.host->is_running());
}

TEST_CASE("unknown modules fail to import", "[engine]") {
    Fixture f;
    const auto result = f.engine->import("lunebar:/t/missing.js");
    REQUIRE_FALSE(result);
    REQUIRE(result.error().message.contains("no built-in module"));
    REQUIRE_FALSE(f.engine->import("lodash"));
}

TEST_CASE("deliveries during a host call run before it returns", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/reenter.js");
    REQUIRE(f.records == std::vector<std::string>{"cb 7", "after"});
    REQUIRE_FALSE(f.host->is_running());
}

TEST_CASE("only rejections left unhandled are reported", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/reject.js");
    REQUIRE(f.uncaught.size() == 1);
    REQUIRE(f.uncaught[0].first == Uncaught::Rejection);
    REQUIRE(f.uncaught[0].second.message == "lost");
}

TEST_CASE("a reason that rejects another promise drops neither rejection", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/reject_getter.js");
    REQUIRE(f.uncaught.size() == 2);
}

TEST_CASE("what a callback or a job throws is reported and the entry goes on", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/callback_throws.js");
    f.engine->dispatch({1, "event", Value()});
    REQUIRE(f.uncaught.size() == 1);
    REQUIRE(f.uncaught[0].first == Uncaught::Callback);
    REQUIRE(f.uncaught[0].second.name == "TypeError");
    REQUIRE(f.uncaught[0].second.message == "nope");
    f.import_ok("lunebar:/t/job_throws.js");
    REQUIRE(f.uncaught.size() == 2);
    REQUIRE(f.uncaught[1].first == Uncaught::Job);
    REQUIRE_FALSE(f.host->is_running());
}

TEST_CASE("values round trip", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/values.js");
    REQUIRE(f.records[0] == R"({"a":[1,2.5,"x",null,true]})");
}

TEST_CASE("json values are parsed by the engine", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/json.js");
    REQUIRE(f.records[0] == "object:1:x:true");
}

TEST_CASE("a cyclic value is a type error, not a stack overflow", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/cycle.js");
    REQUIRE(f.records[0].starts_with("TypeError: echo: a value nested more than"));
}

TEST_CASE("what cannot cross is a type error naming the function", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/unusual.js");
    REQUIRE(f.records[0] ==
            "TypeError: echo: a function can't cross to the host; pass a callback id");
    REQUIRE(f.records[1] == "TypeError: echo: can't pass a symbol");
    REQUIRE(f.records[2] == "TypeError: echo: can't pass a bigint");
    REQUIRE(f.records[3] == R"([null,1099511627776,3,-7,"é€😀"])");
    REQUIRE(f.records[4] == R"({"1":"one","2":"two","b":1,"a":2})");
    REQUIRE(f.records[5] == "{}");
}

TEST_CASE("host errors reach JS as errors of the right name", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/errors.js");
    REQUIRE(f.records == std::vector<std::string>{
                             "TypeError|fail_invalid: bad input|true", "TypeError|misused|true",
                             "Error|broke|false", "AbortError|cancelled|false",
                             "Error|too slow|false",
                             "TypeError|need_string: argument 1: expected a string, got null"});
}

TEST_CASE("set_dispatch only takes a function", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/dispatch_type.js");
    REQUIRE(f.records == std::vector<std::string>{"TypeError"});
}

TEST_CASE("a runaway callback is interrupted", "[engine]") {
    Fixture f({.entry_limit = 50ms});
    f.import_ok("lunebar:/t/spin.js");
    const auto start = std::chrono::steady_clock::now();
    f.engine->dispatch({1, "event", Value()});
    REQUIRE(std::chrono::steady_clock::now() - start < 2s);
    REQUIRE(f.uncaught.size() == 1);
    REQUIRE(f.uncaught[0].first == Uncaught::Callback);
    REQUIRE_FALSE(f.host->is_running());
    // The next entry gets a fresh clock.
    f.import_ok("lunebar:/t/lib.js");
}

TEST_CASE("garbage collection frees unreferenced objects", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/weak.js");
    REQUIRE(f.records == std::vector<std::string>{"true"});
}

TEST_CASE("memory stats grow with what JS holds", "[engine]") {
    Fixture f;
    const auto before = f.engine->memory();
    f.import_ok("lunebar:/t/main.js");
    const auto after = f.engine->memory();
    REQUIRE(before.bytes > 0);
    REQUIRE(after.bytes > before.bytes);
    REQUIRE(after.functions > before.functions);
}

TEST_CASE("shutdown drops queued deliveries and later dispatches do nothing", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/main.js");
    f.host->queue({1, "late", Value()});
    f.engine->shutdown();
    REQUIRE_FALSE(f.host->next_queued());
    const auto recorded = f.records.size();
    f.engine->dispatch({2, "after", Value()});
    REQUIRE(f.records.size() == recorded);
}

TEST_CASE("host functions are freed with the engine", "[engine]") {
    auto witness = std::make_shared<int>(0);
    const std::weak_ptr<int> weak = witness;
    EngineHost host(ModuleLoader(kFiles), [](Uncaught, const JsError&) {});
    host.add_with_args("held",
                       [witness = std::move(witness)](const Args&) { return Value(*witness); });
    {
        const auto engine = make_quickjs_engine(host);
        REQUIRE_FALSE(weak.expired());
    }
    REQUIRE(weak.expired());
}

namespace {

// `kFiles` precompiled: bytecode and no source, as the built-ins are embedded.
struct Precompiled {
    std::vector<EmbeddedFile> sources = [] {
        std::vector<EmbeddedFile> files;
        std::ranges::copy_if(kFiles, std::back_inserter(files),
                             [](const EmbeddedFile& file) { return file.path != "t/syntax.js"; });
        return files;
    }();
    std::vector<CompiledModule> modules = compile_builtins(ModuleLoader(sources));
    std::vector<EmbeddedFile> table;

    Precompiled() {
        for (const auto& module : modules) {
            table.push_back({module.path, {}, module.bytecode});
        }
    }
};

} // namespace

TEST_CASE("precompiled modules behave like their source", "[engine][bytecode]") {
    const Precompiled compiled;
    Fixture f({}, compiled.table);
    f.import_ok("lunebar:/t/main.js");
    f.engine->dispatch({3, "ok", Value::object({{"n", Value(1)}})});
    REQUIRE(f.records == std::vector<std::string>{"42", "job", R"(3:ok:{"n":1})"});
}

TEST_CASE("an error from precompiled code still names its file and line", "[engine][bytecode]") {
    const Precompiled compiled;
    Fixture f({}, compiled.table);
    const auto result = f.engine->import("lunebar:/t/throws.js");
    REQUIRE_FALSE(result);
    REQUIRE(result.error().message == "bad");
    REQUIRE(result.error().file == "lunebar:/t/throws.js");
    REQUIRE(result.error().line == 3);
}

TEST_CASE("bytecode from another library version fails loudly, by module", "[engine][bytecode]") {
    Precompiled compiled;
    for (auto& module : compiled.modules) {
        if (module.path == "t/lib.js") {
            module.bytecode[0] = static_cast<char>(module.bytecode[0] + 1);
        }
    }
    compiled.table.clear();
    for (const auto& module : compiled.modules) {
        compiled.table.push_back({module.path, {}, module.bytecode});
    }
    Fixture f({}, compiled.table);
    const auto result = f.engine->import("lunebar:/t/main.js");
    REQUIRE_FALSE(result);
    REQUIRE(result.error().message.contains("can't load the precompiled lunebar:/t/lib.js"));
}

TEST_CASE("a module that does not compile stops the precompile, by name", "[engine][bytecode]") {
    constexpr EmbeddedFile broken[] = {{"t/syntax.js", "export const = ;"}};
    REQUIRE_THROWS_WITH(compile_builtins(ModuleLoader(broken)),
                        Catch::Matchers::ContainsSubstring("lunebar:/t/syntax.js"));
    constexpr EmbeddedFile dangling[] = {{"t/a.js", "import './nowhere.js';"}};
    REQUIRE_THROWS(compile_builtins(ModuleLoader(dangling)));
}

namespace {

constexpr EmbeddedFile kGeneratedFiles[] = {
    {"t/free.js",
     "__host.free(5);\n"
     "try { __host.free('x'); } catch (e) { __host.free(100 + (e instanceof TypeError)); }\n"
     "__host.free(__host.monotonic_us() > 0 ? 7 : 8);\n"},
};

// The core group as the generated code registers it: only what the test reads does anything.
struct CoreHandlers final : bindings::core::Handlers {
    std::vector<std::uint32_t> freed;

    Value info() override { return {}; }
    Value exit(std::int64_t /*code*/) override { return {}; }
    Value free(std::uint32_t handle) override {
        freed.push_back(handle);
        return {};
    }
    Value handle_counts() override { return {}; }
    Value track_module(std::string /*path*/) override { return {}; }
    Value log(std::string /*level*/, std::string /*source*/, std::optional<std::string> /*widget*/,
              std::optional<std::string> /*file*/, std::int64_t /*line*/,
              std::string /*message*/) override {
        return {};
    }
    Value print(std::string /*text*/, std::optional<bool> /*stderr*/) override { return {}; }
    Value file_exists(std::string /*path*/) override { return {}; }
    Value monotonic_us() override { return Value(std::int64_t{42}); }
    Value real_us() override { return {}; }
};

struct HostRegistrar {
    EngineHost& host;
    void register_function(std::string_view name, HostFn fn) {
        host.add(std::string(name), std::move(fn));
    }
};

} // namespace

TEST_CASE("the generated registrars plug straight into the engine", "[engine][generated]") {
    EngineHost host(ModuleLoader(kGeneratedFiles), [](Uncaught, const JsError&) {});
    CoreHandlers handlers;
    HostRegistrar registrar{host};
    bindings::core::register_handlers(registrar, handlers);
    const auto engine = make_quickjs_engine(host);
    REQUIRE(engine->import("lunebar:/t/free.js"));
    REQUIRE(handlers.freed == std::vector<std::uint32_t>{5, 101, 7});
}

TEST_CASE("runaway recursion is an exception JS can catch, not a crash", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/recurse.js");
    REQUIRE(f.records.size() == 2);
    REQUIRE(f.records[0].ends_with("Error"));
    REQUIRE(f.records[1] == "still running");
}

TEST_CASE("an import that never ends is interrupted and JS cannot catch it", "[engine]") {
    Fixture f({.entry_limit = 50ms});
    const auto result = f.engine->import("lunebar:/t/spin_import.js");
    REQUIRE_FALSE(result);
    REQUIRE(result.error().message.contains("interrupted"));
    REQUIRE(f.records.empty());
    REQUIRE_FALSE(f.host->is_running());
    f.import_ok("lunebar:/t/lib.js");
}

TEST_CASE("JS may shut its own engine down mid-entry", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/quit.js");
    f.engine->dispatch({1, "go", Value()});
    // The entry finishes; what follows the shutdown still runs, and later deliveries do nothing.
    REQUIRE(f.records == std::vector<std::string>{"start 1", "end 1"});
    f.engine->dispatch({2, "go", Value()});
    REQUIRE(f.records.size() == 2);
    REQUIRE_FALSE(f.host->is_running());
}

TEST_CASE("a callback that replaces the dispatch function is not freed under itself", "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/replace_dispatch.js");
    f.engine->dispatch({1, "go", Value()});
    REQUIRE(f.records == std::vector<std::string>{"survived"});
    REQUIRE(f.uncaught.empty());
}

TEST_CASE("an own __proto__ key stays a property, and a value that fails to build is an error",
          "[engine]") {
    Fixture f;
    f.import_ok("lunebar:/t/proto.js");
    REQUIRE(f.records == std::vector<std::string>{"__proto__,a|true", "Error", "Error"});
}

TEST_CASE("a module that rejects after an await is the import's error", "[engine]") {
    Fixture f;
    const auto result = f.engine->import("lunebar:/t/late_reject.js");
    REQUIRE_FALSE(result);
    REQUIRE(result.error().name == "RangeError");
    REQUIRE(f.uncaught.empty());
}

TEST_CASE("the version is the running library's, not the headers'", "[engine]") {
    REQUIRE_FALSE(quickjs_version().empty());
    REQUIRE(quickjs_version() == JS_GetVersion());
}
