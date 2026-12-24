#include "lunebar/core/error.hpp"
#include "lunebar/platform/pulse/connection.hpp"

#include "../src/pulse/convert.hpp"
#include "test_context.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>

using namespace lunebar;
using namespace lunebar::platform::pulse;
using namespace std::chrono_literals;

namespace {

// A server that is not there: the connection waits for one, as it does at login.
class NoServer {
public:
    NoServer() { setenv("PULSE_SERVER", "unix:/nonexistent/lunebar-test-pulse", 1); }
    ~NoServer() { unsetenv("PULSE_SERVER"); }
    NoServer(const NoServer&) = delete;
    NoServer& operator=(const NoServer&) = delete;
};

} // namespace

// A server named that is not there is refused at once, and nothing is left behind.
TEST_CASE("a server that is not there fails the connection", "[platform][pulse]") {
    const NoServer none;
    const testing::TestContext context;
    int calls = 0;
    CHECK_THROWS_AS(
        Connection::open({.state = [&](State) { ++calls; },
                          .event = [&](Facility, Operation, std::uint32_t) { ++calls; }}),
        core::Error);
    // libpulse reports its states while the connection is attempted; nothing comes after.
    calls = 0;
    context.pump_for(20ms);
    CHECK(calls == 0);
}

TEST_CASE("volumes are libpulse's channel volumes, valid for 1 to 32 channels",
          "[platform][pulse]") {
    const auto stereo = cvolume_of({kNormalVolume / 2, kNormalVolume});
    CHECK(pa_cvolume_valid(&stereo) != 0);
    CHECK(stereo.channels == 2);
    CHECK(stereo.values[0] == kNormalVolume / 2);
    CHECK(pa_cvolume_valid(&(const pa_cvolume&)cvolume_of({})) == 0);
    CHECK(pa_cvolume_valid(&(const pa_cvolume&)cvolume_of(Volumes(kMaxChannels + 1, 0))) == 0);
}

TEST_CASE("a sink's record becomes a plain device", "[platform][pulse]") {
    pa_proplist* const props = pa_proplist_new();
    pa_proplist_sets(props, "node.nick", "Speakers");
    pa_sink_port_info port{};
    port.name = "analog-output";
    port.description = "Analog Output";
    port.available = PA_PORT_AVAILABLE_NO;
    port.type = PA_DEVICE_PORT_TYPE_HEADPHONES;
    pa_sink_port_info* ports[] = {&port};
    pa_sink_info info{};
    info.name = "alsa_output.pci";
    info.index = 7;
    info.description = nullptr;
    info.proplist = props;
    info.mute = 1;
    info.n_ports = 1;
    info.ports = ports;
    info.active_port = &port;
    pa_cvolume_set(&info.volume, 2, PA_VOLUME_NORM);

    const auto device = device_of(info);
    pa_proplist_free(props);

    CHECK(device.index == 7);
    CHECK(device.name == "alsa_output.pci");
    CHECK(device.description.empty());
    CHECK(device.props.at("node.nick") == "Speakers");
    CHECK(device.volume == Volumes{kNormalVolume, kNormalVolume});
    CHECK(device.mute);
    REQUIRE(device.ports.size() == 1);
    CHECK(device.ports[0].available == Availability::No);
    CHECK(device.ports[0].type == PortType::Headphones);
    CHECK(device.active_port == "analog-output");
    CHECK_FALSE(device.monitor_of_sink);
}

TEST_CASE("a source that monitors a sink says which", "[platform][pulse]") {
    pa_proplist* const props = pa_proplist_new();
    pa_source_info info{};
    info.proplist = props;
    info.monitor_of_sink = 4;
    CHECK(device_of(info).monitor_of_sink == 4);
    info.monitor_of_sink = PA_INVALID_INDEX;
    CHECK_FALSE(device_of(info).monitor_of_sink);
    pa_proplist_free(props);
}

// With a server of the developer's own: `LUNEBAR_TEST_PULSE=1 platform_test "[pulse]"`.
TEST_CASE("the running audio server lists its sinks", "[platform][pulse]") {
    if (std::getenv("LUNEBAR_TEST_PULSE") == nullptr) {
        SKIP("needs an audio server; set LUNEBAR_TEST_PULSE=1");
    }
    const testing::TestContext context;
    bool ready = false;
    auto connection = Connection::open(
        {.state = [&](State state) { ready = state == State::Ready; }, .event = nullptr});
    REQUIRE(context.pump([&] { return ready; }, 5s));
    std::vector<Device> sinks;
    bool ended = false;
    connection->sinks({.item = [&](Device sink) { sinks.push_back(std::move(sink)); },
                       .end = [&] { ended = true; }});
    REQUIRE(context.pump([&] { return ended; }, 5s));
    CHECK_FALSE(sinks.empty());
    CHECK_FALSE(sinks.front().name.empty());
    std::optional<Server> server;
    connection->server([&](Server found) { server = std::move(found); });
    REQUIRE(context.pump([&] { return server.has_value(); }, 5s));
    CHECK(server->default_sink);
}

TEST_CASE("a connection closed with queries in flight runs no callback", "[platform][pulse]") {
    if (std::getenv("LUNEBAR_TEST_PULSE") == nullptr) {
        SKIP("needs an audio server; set LUNEBAR_TEST_PULSE=1");
    }
    const testing::TestContext context;
    bool ready = false;
    auto connection = Connection::open(
        {.state = [&](State state) { ready = ready || state == State::Ready; }, .event = nullptr});
    REQUIRE(context.pump([&] { return ready; }, 5s));
    int answers = 0;
    connection->sinks({.item = [&](const Device&) { ++answers; }, .end = [&] { ++answers; }});
    connection->server([&](const Server&) { ++answers; });
    connection.reset();
    context.pump_for(100ms);
    CHECK(answers == 0);
}

TEST_CASE("a query libpulse refuses still ends its listing", "[platform][pulse]") {
    if (std::getenv("LUNEBAR_TEST_PULSE") == nullptr) {
        SKIP("needs an audio server; set LUNEBAR_TEST_PULSE=1");
    }
    const testing::TestContext context;
    auto connection = Connection::open({.state = nullptr, .event = nullptr});
    int items = 0;
    int ends = 0;
    // Not connected yet, so libpulse refuses the query.
    connection->sinks({.item = [&](const Device&) { ++items; }, .end = [&] { ++ends; }});
    CHECK(ends == 1);
    CHECK(items == 0);
}
