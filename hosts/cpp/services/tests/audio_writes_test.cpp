#include "lunebar/contract/host_error.hpp"
#include "lunebar/services/audio/writes.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cmath>

using namespace lunebar::services::audio;
using lunebar::contract::HostError;
using lunebar::contract::Value;

namespace {

Snapshot snapshot() {
    Device sink;
    sink.id = "speakers";
    sink.port = "jack";
    Stream recording;
    recording.id = 3;
    recording.volume = 20.0;
    Snapshot result;
    result.default_sink = "speakers";
    result.sinks = {sink};
    result.recordings = {recording};
    return result;
}

} // namespace

TEST_CASE("targets follow the list and the defaults", "[services][audio]") {
    const auto s = snapshot();
    const auto sink = write_target(s, std::nullopt, Value(), "volume");
    CHECK(sink.target == Target::sink("speakers"));
    CHECK(sink.part == Part::Volume);
    const auto recording = write_target(s, "recordings", Value(std::int64_t{3}), "muted");
    CHECK(recording.target == Target::recording(3));
    CHECK(recording.part == Part::Muted);
    CHECK_THROWS_AS(write_target(s, std::nullopt, Value(), "mic_volume"), HostError); // no source
    CHECK_THROWS_AS(write_target(s, "recordings", Value(std::int64_t{-1}), "muted"), HostError);
}

TEST_CASE("fields are matched by list, and a bad one never asks for a default",
          "[services][audio]") {
    const Snapshot none;
    for (const std::string field : {"port", "mic_port", "mic_mic_volume"}) {
        CHECK_THROWS_WITH(write_target(none, std::nullopt, Value(), field),
                          std::string("audio: ") + field + " isn't writable");
    }
    CHECK_THROWS_AS(write_target(none, "streams", Value(std::int64_t{1}), "port"), HostError);
    CHECK_THROWS_AS(write_target(none, "sinks", Value("x"), "mic_volume"), HostError);
    CHECK_THROWS_WITH(write_target(none, std::nullopt, Value(), "mic_volume"),
                      "audio: no default source");
}

TEST_CASE("the current value is read from the snapshot", "[services][audio]") {
    const auto s = snapshot();
    CHECK(current(s, Target::sink("speakers"), Part::Port) == Value("jack"));
    CHECK(current(s, Target::recording(3), Part::Volume) == Value(20.0));
    CHECK(current(s, Target::stream(9), Part::Muted) == Value());
}

TEST_CASE("levels are clamped floats", "[services][audio]") {
    CHECK(checked(Part::Volume, Value(std::int64_t{-5}), 100.0) == Value(0.0));
    CHECK(checked(Part::Volume, Value(std::int64_t{500}), 150.0) == Value(150.0));
    CHECK_FALSE(checked(Part::Volume, Value(std::nan("")), 100.0));
    CHECK_FALSE(checked(Part::Muted, Value("yes"), 100.0));
    CHECK(checked(Part::Port, Value("hdmi"), 100.0) == Value("hdmi"));
}
