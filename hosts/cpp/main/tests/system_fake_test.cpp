#include "lunebar/services/system/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "../src/system_fake.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar;
using contract::Value;

namespace {

Value snapshot_value() {
    return Value::object(
        {{"cpu", Value(12.5)},
         {"cpu_history", Value::array({Value(10.0), Value(12.5)})},
         {"cpu_model", Value("Model")},
         {"threads", Value(8)},
         {"memory", Value::object({{"total", Value(1000)},
                                   {"available", Value(400)},
                                   {"swap_total", Value(100)},
                                   {"swap_free", Value(50)}})},
         {"load", Value::array({Value(1.0), Value(2.0), Value(3.0)})},
         {"cores", Value::array({Value::object({{"id", Value("cpu0")}, {"usage", Value(5.0)}})})},
         {"disks", Value::array({Value::object({{"mount", Value("/")}, {"total", Value(10)}})})},
         {"processes", Value::array({Value::object(
                           {{"pid", Value(7)}, {"name", Value("sh")}, {"cpu", Value(1.5)}})})}});
}

} // namespace

TEST_CASE("a test's plain object is a system snapshot", "[main][fakes]") {
    const auto snapshot = app::system_snapshot_of(snapshot_value());
    CHECK(snapshot.available); // true unless the test says otherwise
    CHECK(snapshot.cpu == 12.5);
    CHECK(snapshot.cpu_history == std::vector<double>{10.0, 12.5});
    CHECK(snapshot.cpu_model == "Model");
    CHECK(snapshot.threads == 8);
    REQUIRE(snapshot.memory);
    CHECK(snapshot.memory->available == 400);
    CHECK(snapshot.memory->swap_free == 50);
    CHECK(snapshot.load == std::array<double, 3>{1.0, 2.0, 3.0});
    CHECK(snapshot.cores.size() == 1);
    CHECK(snapshot.cores[0].usage == 5.0);
    CHECK_FALSE(snapshot.cores[0].frequency);
    CHECK(snapshot.disks[0].total == 10);
    CHECK(snapshot.processes[0].pid == 7);
    CHECK_FALSE(app::system_snapshot_of(Value::object({{"available", Value(false)}})).available);
}

TEST_CASE("the first snapshot of the fake replaces the real backend", "[main][fakes]") {
    testing::FakeScheduler scheduler;
    services::Registry registry;
    // A real backend would read this machine: the service must read the fake instead.
    registry.add({.name = "system",
                  .options = {"interval"},
                  .check = services::system::SystemService::check_option,
                  .lingers = false,
                  .make = [&] -> std::shared_ptr<services::Service> {
                      return services::system::SystemService::make(
                          scheduler, std::make_shared<services::system::FakeBackend>());
                  }});
    app::SystemFake fake(registry);
    const auto service = registry.get("system");
    CHECK_FALSE(service->published()->is_ready());
    fake.set(snapshot_value());
    CHECK(service->published()->values().get("cpu") == Value(12.5));
    auto lease = service->feeds()->acquire("processes");
    CHECK(fake.following().get("processes") == Value(true));
    CHECK(fake.following().get("details") == Value(false));
    CHECK_THROWS_AS(fake.take_requests(), contract::HostError);
}
