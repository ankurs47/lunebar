// The names and commands JS answers to, without an engine: the test plays JS.
#include "lunebar/bridge/ipc.hpp"
#include "lunebar/contract/host_error.hpp"
#include "lunebar/core/error.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

#include <deque>

using namespace lunebar;
using namespace std::chrono_literals;
using bridge::IpcAnswer;
using bridge::IpcHandlers;
using contract::HostError;
using contract::Value;
using contract::bindings::EventEmitter;

namespace {

// What JS was sent, in order, as `{ request, args }`.
struct Inbox {
    std::shared_ptr<std::deque<Value>> calls = std::make_shared<std::deque<Value>>();

    [[nodiscard]] EventEmitter emitter() const {
        return {.send = [calls = calls](std::string_view kind, Value payload) {
            CHECK(kind == "call");
            calls->push_back(std::move(payload));
        }};
    }
    [[nodiscard]] std::uint32_t request() const {
        return static_cast<std::uint32_t>(calls->back().get("request").as_i64().value_or(0));
    }
};

struct Asked {
    std::optional<IpcAnswer> answer;
    bool cancelled = false;
};

struct Harness {
    testing::FakeScheduler scheduler;
    IpcHandlers handlers{scheduler};
    core::TaskScope scope;

    // Starts a call; its outcome is in the returned state once it ends.
    std::shared_ptr<Asked> call(IpcHandlers::Kind kind, std::string name,
                                contract::ValueArray args = {}) {
        auto asked = std::make_shared<Asked>();
        scope.spawn(
            [](std::stop_token stop, IpcHandlers* handlers, IpcHandlers::Kind which,
               std::string called, contract::ValueArray arguments,
               std::shared_ptr<Asked> out) -> core::Task<void> {
                try {
                    out->answer = co_await handlers->call(which, std::move(called),
                                                          std::move(arguments), stop);
                } catch (const core::Error&) {
                    out->cancelled = true;
                }
            },
            &handlers, kind, std::move(name), std::move(args), asked);
        scheduler.run_until_idle();
        return asked;
    }
};

} // namespace

TEST_CASE("a handler gets its args and its reply is the answer", "[bridge][ipc]") {
    Harness h;
    const Inbox inbox;
    const auto registration = h.handlers.ipc_on("join", inbox.emitter());
    const auto asked = h.call(IpcHandlers::Kind::Handler, "join", {Value("a"), Value("b")});
    REQUIRE(inbox.calls->size() == 1);
    CHECK(inbox.calls->front().get("args") == Value::array({Value("a"), Value("b")}));
    CHECK_FALSE(asked->answer);
    (void)h.handlers.ipc_reply(inbox.request(), true, Value("a+b"));
    h.scheduler.run_until_idle();
    REQUIRE(asked->answer);
    CHECK(*asked->answer == Value("a+b"));
}

TEST_CASE("a failed handler is the error text", "[bridge][ipc]") {
    Harness h;
    const Inbox inbox;
    const auto registration = h.handlers.ipc_on("boom", inbox.emitter());
    const auto asked = h.call(IpcHandlers::Kind::Handler, "boom");
    (void)h.handlers.ipc_reply(inbox.request(), false, Value("no vpn"));
    h.scheduler.run_until_idle();
    REQUIRE(asked->answer);
    REQUIRE_FALSE(*asked->answer);
    CHECK(asked->answer->error() == "no vpn");
}

TEST_CASE("one handler per name, and the name is snake_case", "[bridge][ipc]") {
    testing::FakeScheduler scheduler;
    IpcHandlers handlers(scheduler);
    const Inbox inbox;
    const auto first = handlers.ipc_on("theme", inbox.emitter());
    CHECK_THROWS_AS(handlers.ipc_on("theme", inbox.emitter()), HostError);
    for (const auto* bad : {"", "Theme", "a-b", "a b"}) {
        CHECK_THROWS_AS(handlers.ipc_on(bad, inbox.emitter()), HostError);
    }
    CHECK(handlers.names() == std::vector<std::string>{"theme"});
}

TEST_CASE("a freed registration frees its name", "[bridge][ipc]") {
    testing::FakeScheduler scheduler;
    IpcHandlers handlers(scheduler);
    const Inbox inbox;
    auto first = handlers.ipc_on("theme", inbox.emitter());
    first.reset();
    CHECK(handlers.names().empty());
    CHECK_NOTHROW(handlers.ipc_on("theme", inbox.emitter()));
}

TEST_CASE("an unknown name lists the known ones", "[bridge][ipc]") {
    Harness h;
    const auto none = h.call(IpcHandlers::Kind::Handler, "x");
    REQUIRE(none->answer);
    CHECK(none->answer->error() == "no handler named 'x'; the config registers none (bar.ipc.on)");
    const Inbox inbox;
    const auto a = h.handlers.ipc_on("a", inbox.emitter());
    const auto b = h.handlers.ipc_on("b", inbox.emitter());
    const auto some = h.call(IpcHandlers::Kind::Handler, "x");
    CHECK(some->answer->error() == "no handler named 'x'; handlers: a, b");
    const auto command = h.call(IpcHandlers::Kind::Command, "reload");
    CHECK(command->answer->error() == "'reload' has no answer in this config's runtime");
}

TEST_CASE("a handler that doesn't answer in time is given up on", "[bridge][ipc]") {
    Harness h;
    const Inbox inbox;
    const auto registration = h.handlers.ipc_on("slow", inbox.emitter());
    const auto asked = h.call(IpcHandlers::Kind::Handler, "slow");
    h.scheduler.advance(IpcHandlers::kAnswerLimit + 1ms);
    h.scheduler.run_until_idle();
    REQUIRE(asked->answer);
    CHECK(asked->answer->error() == "'slow' didn't answer within 10 s");
    // A late answer finds nobody.
    CHECK_NOTHROW(h.handlers.ipc_reply(inbox.request(), true, Value("late")));
}

TEST_CASE("abandoning fails what is waiting", "[bridge][ipc]") {
    Harness h;
    const Inbox inbox;
    const auto registration = h.handlers.ipc_on("vpn", inbox.emitter());
    const auto asked = h.call(IpcHandlers::Kind::Handler, "vpn");
    h.handlers.abandon();
    h.scheduler.run_until_idle();
    REQUIRE(asked->answer);
    CHECK(asked->answer->error() == "'vpn' was dropped before it answered (a reload?)");
}

TEST_CASE("a cancelled call forgets its request", "[bridge][ipc]") {
    Harness h;
    const Inbox inbox;
    const auto registration = h.handlers.ipc_on("vpn", inbox.emitter());
    const auto asked = h.call(IpcHandlers::Kind::Handler, "vpn");
    h.scope.request_stop();
    h.scheduler.run_until_idle();
    CHECK(asked->cancelled);
    CHECK_NOTHROW(h.handlers.ipc_reply(inbox.request(), true, Value("late")));
}

TEST_CASE("a command is answered like a handler", "[bridge][ipc]") {
    Harness h;
    const Inbox inbox;
    const auto registration = h.handlers.ipc_command("info", inbox.emitter());
    CHECK(h.handlers.names().empty());
    const auto asked = h.call(IpcHandlers::Kind::Command, "info");
    (void)h.handlers.ipc_reply(inbox.request(), true, Value::object({{"bars", Value(2)}}));
    h.scheduler.run_until_idle();
    REQUIRE(asked->answer);
    CHECK(*asked->answer == Value::object({{"bars", Value(2)}}));
}
