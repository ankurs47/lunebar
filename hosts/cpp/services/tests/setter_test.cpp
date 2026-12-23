#include "lunebar/core/primitives.hpp"
#include "lunebar/services/battery/snapshot.hpp"
#include "lunebar/services/setter.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>

#include <deque>

using namespace lunebar;
using namespace lunebar::services;
using contract::Value;

namespace {

// A setter whose writes end when the test says.
struct Sending {
    testing::FakeScheduler scheduler;
    std::deque<std::pair<std::int64_t, std::shared_ptr<core::ReadyGate>>> sent;
    std::shared_ptr<Setter> setter = Setter::make(
        "test", [this](const std::string&, const Value& value) -> Write { return send(value); });

    Write send(Value value) {
        const auto gate = std::make_shared<core::ReadyGate>();
        sent.emplace_back(value.as_i64().value_or(-1), gate);
        co_await gate->wait(scheduler, {});
    }

    // Answers the oldest write, and lets the setter hear of it.
    std::int64_t answer_first() {
        auto [value, gate] = sent.front();
        sent.pop_front();
        gate->mark_ready();
        scheduler.run_until_idle();
        return value;
    }
};

} // namespace

TEST_CASE("writes behind one in flight coalesce to the newest", "[services][setter]") {
    Sending s;
    const Value current(std::int64_t{10});
    for (const std::int64_t value : {20, 30, 40, 50}) {
        s.setter->write("volume", Value(value), current);
    }
    REQUIRE(s.sent.size() == 1);
    CHECK(s.answer_first() == 20);
    REQUIRE(s.sent.size() == 1);
    CHECK(s.answer_first() == 50); // only the newest waited
    CHECK(s.sent.empty());
}

TEST_CASE("equal values are not sent", "[services][setter]") {
    Sending s;
    s.setter->write("volume", Value(std::int64_t{10}), Value(std::int64_t{10}));
    CHECK(s.sent.empty()); // equal to the current value
    s.setter->write("volume", Value(std::int64_t{20}), Value(std::int64_t{10}));
    s.setter->write("volume", Value(std::int64_t{20}), Value(std::int64_t{10}));
    s.answer_first();
    CHECK(s.sent.empty()); // equal to the one in flight
}

TEST_CASE("going back to the value in flight sends nothing more", "[services][setter]") {
    Sending s;
    const Value current(std::int64_t{10});
    for (const std::int64_t value : {20, 30, 20}) {
        s.setter->write("volume", Value(value), current);
    }
    CHECK(s.answer_first() == 20);
    CHECK(s.sent.empty());
}

TEST_CASE("keys are independent and an answer frees the key", "[services][setter]") {
    Sending s;
    const Value current(std::int64_t{0});
    s.setter->write("a", Value(std::int64_t{1}), current);
    s.setter->write("b", Value(std::int64_t{2}), current);
    CHECK(s.sent.size() == 2);
    s.answer_first();
    s.answer_first();
    s.setter->write("a", Value(std::int64_t{3}), current);
    CHECK(s.sent.size() == 1); // "a" is idle again
}

TEST_CASE("a whole float is the same as the integer", "[services][setter]") {
    CHECK(same(Value(50.0), Value(std::int64_t{50})));
    CHECK_FALSE(same(Value(50.5), Value(std::int64_t{50})));
    CHECK(same(Value::array({Value(1.0)}), Value::array({Value(std::int64_t{1})})));
    CHECK_FALSE(same(Value("1"), Value(std::int64_t{1})));
}

TEST_CASE("an async method holds its feed and fails as the service's action",
          "[services][setter]") {
    Sending s;
    const auto fake = std::make_shared<battery::FakeBackend>();
    auto backed = Backed<battery::Snapshot, bool>::make(
        s.scheduler, contract::services::tables::kBattery, fake,
        [](const Feeds& feeds) { return feeds.running("battery"); },
        [](const battery::Snapshot&) { return std::vector<Value>(8); });
    backed->feeds()->set_linger(std::chrono::milliseconds(0));
    core::TaskScope scope;
    std::optional<contract::HostError> failure;
    bool done = false;
    scope.spawn(
        [](std::shared_ptr<Backed<battery::Snapshot, bool>> service,
           std::optional<contract::HostError>& thrown, bool& finished) -> core::Task<void> {
            try {
                (void)co_await service->run_async("join", "battery", []() -> Write {
                    throw core::Error::failed("no secrets");
                    co_return;
                }());
            } catch (const contract::HostError& error) {
                thrown = error;
            }
            finished = true;
        },
        backed, failure, done);
    s.scheduler.run_until_idle();
    REQUIRE(done);
    REQUIRE(failure);
    CHECK(std::string(failure->what()) == "battery: join: no secrets");
    s.scheduler.run_until_idle();
    CHECK_FALSE(fake->following()); // released with the call
}

TEST_CASE("an async method outlives the service that made it", "[services][setter]") {
    Sending s;
    const auto gate = std::make_shared<core::ReadyGate>();
    auto fake = std::make_shared<battery::FakeBackend>();
    auto backed = Backed<battery::Snapshot, bool>::make(
        s.scheduler, contract::services::tables::kBattery, fake,
        [](const Feeds& feeds) { return feeds.running("battery"); },
        [](const battery::Snapshot&) { return std::vector<Value>(8); });
    core::TaskScope scope;
    std::string message;
    bool done = false;
    scope.spawn(
        [](core::Task<Value> call, std::string& out, bool& finished) -> core::Task<void> {
            try {
                (void)co_await std::move(call);
            } catch (const contract::HostError& error) {
                out = error.what();
            }
            finished = true;
        },
        backed->run_async(
            "join", "battery",
            [](std::shared_ptr<core::ReadyGate> pending, core::Scheduler* scheduler) -> Write {
                co_await pending->wait(*scheduler, {});
                throw core::Error::failed("no secrets");
            }(gate, &s.scheduler)),
        message, done);
    s.scheduler.run_until_idle();
    CHECK(fake->following()); // held from the call
    backed.reset();           // the service goes while the call is out
    gate->mark_ready();
    s.scheduler.run_until_idle();
    CHECK(done);
    CHECK(message == "battery: join: no secrets");
}

TEST_CASE("a write nobody waits for runs, and a refusal does not stop later ones",
          "[services][setter]") {
    Sending s;
    s.setter->send_logged("first", s.send(Value(std::int64_t{1})));
    s.setter->send_logged("second", s.send(Value(std::int64_t{2})));
    REQUIRE(s.sent.size() == 2); // neither waits for the other
    std::get<1>(s.sent.front())->mark_failed(core::Error::failed("refused"));
    s.scheduler.run_until_idle();
    CHECK(s.answer_first() == 1);
    CHECK(s.answer_first() == 2);
}
