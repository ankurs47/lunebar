#include "lunebar/services/audio/tables.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace lunebar::services::audio;

namespace {

Device device(const std::string& id, const std::string& name = "", Plugged plugged = Plugged::Yes) {
    Device result;
    result.id = id;
    result.name = name;
    result.plugged = plugged;
    return result;
}

Stream stream(std::uint32_t id) {
    Stream result;
    result.id = id;
    return result;
}

std::vector<std::string> ids(const std::vector<Device>& devices) {
    std::vector<std::string> found;
    found.reserve(devices.size());
    for (const auto& each : devices) {
        found.push_back(each.id);
    }
    return found;
}

} // namespace

TEST_CASE("streams name their device and monitor recordings are left out", "[services][audio]") {
    Tables tables;
    tables.sinks[4] = device("speakers");
    tables.sources[7] = device("mic");
    tables.monitors.insert(5);
    tables.streams[30] = {stream(30), 4};
    tables.streams[31] = {stream(31), 99};
    tables.recordings[40] = {stream(40), 7};
    tables.recordings[41] = {stream(41), 5};
    const auto snapshot = tables.snapshot(true);
    CHECK(snapshot.streams[0].device == "speakers");
    CHECK_FALSE(snapshot.streams[1].device); // a sink not heard of yet
    REQUIRE(snapshot.recordings.size() == 1);
    CHECK(snapshot.recordings[0].device == "mic");
}

TEST_CASE("unplugged devices are left out and the default falls back", "[services][audio]") {
    Tables tables;
    tables.sinks[1] = device("hdmi", "", Plugged::Yes);
    tables.sinks[2] = device("optical", "", Plugged::Unknown);
    tables.sinks[3] = device("network");
    tables.sources[4] = device("jacks", "", Plugged::No);
    tables.default_sink = "hdmi";
    // pipewire-pulse names a default source even when nothing is plugged into it.
    tables.default_source = "jacks";
    const auto snapshot = tables.snapshot(true);
    CHECK(ids(snapshot.sinks) == std::vector<std::string>{"hdmi", "network"});
    CHECK(snapshot.default_sink == "hdmi");
    CHECK(snapshot.sources.empty());
    CHECK_FALSE(snapshot.default_source);
}

TEST_CASE("a default that can't tell counts, and one unplugged gives way", "[services][audio]") {
    Tables tables;
    tables.sources[1] = device("laptop_mic", "", Plugged::Unknown);
    tables.sinks[2] = device("speakers", "", Plugged::No);
    tables.sinks[3] = device("headset", "", Plugged::Yes);
    tables.default_source = "laptop_mic";
    tables.default_sink = "speakers";
    const auto snapshot = tables.snapshot(true);
    CHECK(ids(snapshot.sources) == std::vector<std::string>{"laptop_mic"});
    CHECK(snapshot.default_source == "laptop_mic");
    CHECK(ids(snapshot.sinks) == std::vector<std::string>{"headset"});
    CHECK(snapshot.default_sink == "headset");
}

TEST_CASE("devices are ordered by name, then id", "[services][audio]") {
    Tables tables;
    tables.sinks[1] = device("a", "Speakers");
    tables.sinks[2] = device("c", "HDMI");
    tables.sinks[3] = device("b", "HDMI");
    CHECK(ids(tables.snapshot(true).sinks) == std::vector<std::string>{"b", "c", "a"});
}

TEST_CASE("the snapshot says whether the server is there", "[services][audio]") {
    CHECK_FALSE(Tables{}.snapshot(false).available);
    CHECK(Tables{}.snapshot(true).available);
}
