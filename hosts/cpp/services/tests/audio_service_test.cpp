#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/audio/service.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

using namespace lunebar;
using namespace lunebar::services::audio;
using namespace std::chrono_literals;
using contract::HostError;
using contract::Value;

namespace {

Device device(const std::string& id, double volume) {
    Device result;
    result.id = id;
    result.name = id;
    result.short_name = id;
    result.volume = volume;
    return result;
}

Snapshot snapshot() {
    Stream stream;
    stream.id = 5;
    stream.volume = 80.0;
    Snapshot result;
    result.available = true;
    result.default_sink = "speakers";
    result.default_source = "mic";
    result.sinks = {device("headphones", 30.0), device("speakers", 40.0)};
    result.sources = {device("mic", 70.0)};
    result.streams = {stream};
    return result;
}

struct Faked {
    testing::FakeScheduler scheduler;
    std::shared_ptr<FakeBackend> fake = std::make_shared<FakeBackend>();
    std::shared_ptr<AudioService> service = AudioService::make(scheduler, fake);

    Faked() {
        service->feeds()->set_linger(0ms);
        fake->set(snapshot());
    }
    [[nodiscard]] Value values() const { return service->published()->values(); }
    void write(std::optional<std::string_view> list, const Value& id, std::string_view field,
               const Value& value) {
        service->write(list, id, field, value);
        scheduler.run_until_idle();
    }
};

} // namespace

TEST_CASE("the defaults and their levels are published", "[services][audio]") {
    const Faked f;
    CHECK(f.values().get("sink") == Value("speakers"));
    CHECK(f.values().get("volume") == Value(40.0));
    CHECK(f.values().get("mic_volume") == Value(70.0));
    CHECK(f.values().get("sinks").items()[1].get("default") == Value(true));
    CHECK(f.values().get("sinks").items()[0].get("default") == Value(false));
    CHECK(f.values().get("streams").items()[0].get("id") == Value(std::int64_t{5}));
}

TEST_CASE("the backend follows the feeds", "[services][audio]") {
    Faked f;
    CHECK(f.fake->following() == Follow{});
    {
        const auto devices = f.service->feeds()->acquire("devices");
        CHECK(f.fake->following() == Follow{.devices = true, .streams = false});
        const auto streams = f.service->feeds()->acquire("streams");
        CHECK(f.fake->following().streams);
    }
    f.scheduler.run_until_idle();
    CHECK(f.fake->following() == Follow{});
}

TEST_CASE("writes are clamped floats and reach the right target", "[services][audio]") {
    Faked f;
    const auto devices = f.service->feeds()->acquire("devices");
    f.write(std::nullopt, Value(), "volume", Value(std::int64_t{500}));
    f.write(std::nullopt, Value(), "mic_muted", Value(true));
    f.write("streams", Value(std::int64_t{5}), "volume", Value(std::int64_t{50}));
    const std::vector<Request> expected = {
        Request::set_volume(Target::sink("speakers"), 100.0),
        Request::mute(Target::source("mic"), true),
        Request::set_volume(Target::stream(5), 50.0),
    };
    CHECK(f.fake->take_requests() == expected);
    CHECK(f.values().get("volume") == Value(100.0));
}

TEST_CASE("a write equal to the level sends nothing, and bad writes are refused",
          "[services][audio]") {
    Faked f;
    f.write(std::nullopt, Value(), "volume", Value(std::int64_t{40}));
    CHECK(f.fake->take_requests().empty()); // 40 is the level already
    CHECK_THROWS_AS(f.write(std::nullopt, Value(), "volume", Value("loud")), HostError);
    CHECK_THROWS_AS(f.write("streams", Value(std::int64_t{5}), "port", Value("x")), HostError);
    CHECK_THROWS_AS(f.write("nope", Value(), "volume", Value(std::int64_t{1})), HostError);
    CHECK_THROWS_AS(f.write(std::nullopt, Value(), "port", Value("x")), HostError);
    CHECK_THROWS_WITH(f.write(std::nullopt, Value(), "volume", Value("loud")),
                      "audio: volume: a level from 0 to 100");
}

TEST_CASE("max_volume raises the clamp", "[services][audio]") {
    Faked f;
    CHECK(f.service->set_option("max_volume", Value(std::int64_t{150})));
    f.write(std::nullopt, Value(), "volume", Value(std::int64_t{140}));
    CHECK(f.fake->take_requests().front() == Request::set_volume(Target::sink("speakers"), 140.0));
    CHECK(f.values().get("max_volume") == Value(150.0));
    CHECK_FALSE(f.service->set_option("max_volume", Value("x")));
    CHECK_FALSE(AudioService::check_option("volume", Value(1.0)));
    CHECK_FALSE(AudioService::check_option("max_volume", Value(-1.0)));
    f.service->reset_option("max_volume");
    CHECK(f.values().get("max_volume") == Value(100.0));
}

TEST_CASE("max_volume before the first snapshot keeps the fields pending", "[services][audio]") {
    testing::FakeScheduler scheduler;
    const auto service = AudioService::make(scheduler, std::make_shared<FakeBackend>());
    CHECK(service->set_option("max_volume", Value(std::int64_t{150})));
    CHECK_FALSE(service->published()->is_ready());
    CHECK(service->published()->values().get("max_volume") == Value(150.0));
}

TEST_CASE("methods make defaults and move streams", "[services][audio]") {
    Faked f;
    const std::array<Value, 1> headphones = {Value("headphones")};
    f.service->call("make_default_sink", headphones);
    const std::array<Value, 2> move = {Value(std::int64_t{5}), Value("headphones")};
    f.service->call("move_stream", move);
    f.scheduler.run_until_idle();
    const std::vector<Request> expected = {
        Request::make_default(Target::sink("headphones")),
        Request::move(Target::stream(5), "headphones"),
    };
    CHECK(f.fake->take_requests() == expected);
    CHECK(f.values().get("sink") == Value("headphones"));

    const std::array<Value, 2> bad = {Value("x"), Value("y")};
    CHECK_THROWS_AS(f.service->call("move_stream", bad), HostError);
    CHECK_THROWS_AS(f.service->call("make_default_sink", {}), HostError);
    CHECK_THROWS_AS(f.service->call("nope", {}), HostError);
}

TEST_CASE("requests are described as the tests spell them", "[services][audio]") {
    CHECK(describe(Request::set_volume(Target::source("mic"), 100.0)) ==
          "Volume(Source(\"mic\"), 100.0)");
    CHECK(describe(Request::set_volume(Target::sink("a"), 55.5)) == "Volume(Sink(\"a\"), 55.5)");
    CHECK(describe(Request::mute(Target::stream(5), true)) == "Mute(Stream(5), true)");
    CHECK(describe(Request::port(Target::sink("s"), "hdmi")) == "Port(Sink(\"s\"), \"hdmi\")");
    CHECK(describe(Request::make_default(Target::sink("h"))) == "MakeDefault(Sink(\"h\"))");
    CHECK(describe(Request::move(Target::recording(3), "mic")) == "Move(Recording(3), \"mic\")");
}
