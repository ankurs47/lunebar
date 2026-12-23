#include "lunebar/platform/glib_scheduler.hpp"
#include "lunebar/services/audio/pulse.hpp"
#include "lunebar/testing/fake_scheduler.hpp"

#include "audio_fake_connection.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <thread>

using namespace lunebar;
using namespace lunebar::services::audio;
using namespace std::chrono_literals;
using testing::FakePulseConnection;
using testing::PulseScript;

namespace {

constexpr auto kNormal = pulse::kNormalVolume;

pulse::Device sink(std::uint32_t index, const std::string& name) {
    pulse::Device device;
    device.index = index;
    device.name = name;
    device.description = name;
    device.volume = {kNormal / 2, kNormal};
    return device;
}

pulse::Stream playback(std::uint32_t index, std::uint32_t on) {
    pulse::Stream stream;
    stream.index = index;
    stream.name = "stream";
    stream.props = {{"application.name", "Player"}};
    stream.volume = {kNormal};
    stream.device = on;
    return stream;
}

// A backend over fake connections, one per connect, that the test drives.
struct Fixture {
    testing::FakeScheduler scheduler;
    std::vector<std::shared_ptr<PulseScript>> scripts;
    bool refuse_open = false;
    int changed = 0;
    core::TaskScope scope;
    std::shared_ptr<Pulse> pulse = Pulse::make(scheduler, [this](Pulse::Connection::Events events) {
        if (refuse_open) {
            throw core::Error::failed("no server");
        }
        auto script = std::make_shared<PulseScript>();
        script->events = std::move(events);
        script->server = {.default_sink = "speakers", .default_source = "mic"};
        script->sinks = {sink(1, "speakers"), sink(2, "headphones")};
        auto monitor = sink(4, "speakers.monitor");
        monitor.monitor_of_sink = 1;
        script->sources = {sink(3, "mic"), monitor};
        script->sink_inputs = {playback(30, 1)};
        script->source_outputs = {playback(40, 3), playback(41, 4)};
        scripts.push_back(script);
        return std::make_unique<FakePulseConnection>(script);
    });

    Fixture() {
        pulse->listen([this] { ++changed; });
    }

    [[nodiscard]] PulseScript& last() const { return *scripts.back(); }

    // The server says it is ready and answers what was asked.
    void become_ready() const {
        last().events.state(pulse::State::Ready);
        last().flush();
    }

    // How a write ended: its error text, or empty; "pending" if it has not ended.
    std::string finish(services::Write write) {
        auto outcome = std::make_shared<std::string>("pending");
        scope.spawn(
            [](services::Write pending, std::shared_ptr<std::string> out) -> core::Task<void> {
                try {
                    co_await std::move(pending);
                    *out = "";
                } catch (const core::Error& error) {
                    *out = error.what();
                }
            },
            std::move(write), outcome);
        scheduler.run_until_idle();
        pending_ = outcome;
        return *outcome;
    }

    [[nodiscard]] std::string outcome() const { return *pending_; }

    std::shared_ptr<std::string> pending_;
};

} // namespace

TEST_CASE("following connects, and the first answers make the snapshot", "[services][audio]") {
    Fixture f;
    CHECK(f.scripts.empty());
    f.pulse->follow({.devices = true, .streams = false});
    REQUIRE(f.scripts.size() == 1);
    CHECK_FALSE(f.pulse->snapshot().available);
    f.become_ready();

    const auto snapshot = f.pulse->snapshot();
    CHECK(snapshot.available);
    CHECK(snapshot.default_sink == "speakers");
    CHECK(snapshot.default_source == "mic");
    REQUIRE(snapshot.sinks.size() == 2);
    CHECK(snapshot.sinks[0].id == "headphones");
    CHECK(snapshot.sinks[1].volume == 100.0);
    REQUIRE(snapshot.sources.size() == 1); // the monitor is not listed
    CHECK(snapshot.sources[0].id == "mic");
    CHECK(snapshot.streams.empty()); // not followed
    CHECK(f.changed > 0);
    CHECK_FALSE(f.last().subscribed_streams);
}

TEST_CASE("the streams are fetched when they start being followed", "[services][audio]") {
    Fixture f;
    f.pulse->follow({.devices = true, .streams = false});
    f.become_ready();
    f.pulse->follow({.devices = true, .streams = true});
    CHECK(f.last().subscribed_streams);
    f.last().flush();
    const auto snapshot = f.pulse->snapshot();
    REQUIRE(snapshot.streams.size() == 1);
    CHECK(snapshot.streams[0].device == "speakers");
    CHECK(snapshot.streams[0].app == "Player");
    // A recording from the monitor source is a level meter, not a recording.
    REQUIRE(snapshot.recordings.size() == 1);
    CHECK(snapshot.recordings[0].device == "mic");
}

TEST_CASE("an event fetches only the item it names", "[services][audio]") {
    Fixture f;
    f.pulse->follow({.devices = true, .streams = false});
    f.become_ready();
    f.last().log.clear();

    f.last().sinks[1].mute = true;
    f.last().events.event(pulse::Facility::Sink, pulse::Operation::Changed, 2);
    CHECK(f.last().log == std::vector<std::string>{"get sink 2"});
    f.last().flush();
    CHECK(f.pulse->snapshot().sinks[0].muted);

    f.last().events.event(pulse::Facility::Sink, pulse::Operation::Removed, 2);
    CHECK(f.pulse->snapshot().sinks.size() == 1);

    f.last().server.default_sink = "headphones";
    f.last().events.event(pulse::Facility::Server, pulse::Operation::Changed, 0);
    f.last().flush();
    CHECK(f.pulse->snapshot().default_sink == "speakers"); // headphones is gone: the first listed
}

TEST_CASE("unfollowing disconnects and keeps what was heard", "[services][audio]") {
    Fixture f;
    f.pulse->follow({.devices = true, .streams = false});
    f.become_ready();
    f.pulse->follow({});
    f.scheduler.run_until_idle();
    CHECK(f.last().closed);
    CHECK(f.pulse->snapshot().sinks.size() == 2);
    CHECK(f.pulse->snapshot().available);
}

TEST_CASE("a lost server clears the snapshot and is retried", "[services][audio]") {
    Fixture f;
    f.pulse->follow({.devices = true, .streams = false});
    f.become_ready();
    f.last().events.state(pulse::State::Failed);
    CHECK_FALSE(f.pulse->snapshot().available);
    CHECK(f.pulse->snapshot().sinks.empty());
    CHECK(f.scripts.size() == 1);
    f.scheduler.advance(Pulse::kRetry);
    REQUIRE(f.scripts.size() == 2);
    f.become_ready();
    CHECK(f.pulse->snapshot().available);
    CHECK(f.pulse->snapshot().sinks.size() == 2);
}

TEST_CASE("a server that cannot be reached is retried until it can", "[services][audio]") {
    Fixture f;
    f.refuse_open = true;
    f.pulse->follow({.devices = true, .streams = false});
    CHECK(f.scripts.empty());
    f.scheduler.advance(Pulse::kRetry);
    CHECK(f.scripts.empty());
    f.refuse_open = false;
    f.scheduler.advance(Pulse::kRetry);
    CHECK(f.scripts.size() == 1);
}

TEST_CASE("what an older connection says is ignored", "[services][audio]") {
    Fixture f;
    f.pulse->follow({.devices = true, .streams = false});
    const auto old = f.scripts.front();
    f.last().events.state(pulse::State::Failed);
    f.scheduler.advance(Pulse::kRetry);
    REQUIRE(f.scripts.size() == 2);
    old->events.state(pulse::State::Ready);
    old->flush();
    CHECK_FALSE(f.pulse->snapshot().available);
    f.last().events.event(pulse::Facility::Sink, pulse::Operation::Changed, 1);
    old->events.event(pulse::Facility::Sink, pulse::Operation::Removed, 1);
    CHECK_FALSE(f.pulse->snapshot().available);
}

TEST_CASE("a level is sent scaled from the channels the server gave", "[services][audio]") {
    Fixture f;
    f.pulse->follow({.devices = true, .streams = false});
    f.become_ready();
    auto write = f.finish(f.pulse->send(Request::set_volume(Target::sink("speakers"), 50.0)));
    CHECK(write == "pending");
    REQUIRE(f.last().changes.size() == 1);
    // The balance is kept: the left channel was half the right.
    CHECK(f.last().changes[0].what == "set_volume sink speakers [16384 32768 ]");
    f.last().changes[0].done(true);
    f.scheduler.run_until_idle();
    CHECK(f.outcome().empty());
}

TEST_CASE("a refused request ends with the reason", "[services][audio]") {
    Fixture f;
    f.pulse->follow({.devices = true, .streams = false});
    f.become_ready();
    (void)f.finish(f.pulse->send(Request::mute(Target::sink("speakers"), true)));
    f.last().changes.at(0).done(false);
    f.scheduler.run_until_idle();
    CHECK(f.outcome() == "the audio server refused it");
}

TEST_CASE("a request for an item with no known channels cannot be applied", "[services][audio]") {
    Fixture f;
    f.pulse->follow({.devices = true, .streams = false});
    f.become_ready();
    CHECK(f.finish(f.pulse->send(Request::set_volume(Target::sink("unknown"), 10.0))) ==
          "the audio server can't apply that");
    f.last().refuse_changes = true;
    CHECK(f.finish(f.pulse->send(Request::mute(Target::sink("speakers"), true))) ==
          "the audio server can't apply that");
}

TEST_CASE("a request the server never answers ends after the timeout", "[services][audio]") {
    Fixture f;
    f.pulse->follow({.devices = true, .streams = false});
    f.become_ready();
    (void)f.finish(f.pulse->send(Request::port(Target::sink("speakers"), "hdmi")));
    f.scheduler.advance(Pulse::kRequestTimeout);
    CHECK(f.outcome() == "the audio server didn't answer");
}

TEST_CASE("a request made before the connection is ready waits for its fetches",
          "[services][audio]") {
    Fixture f;
    f.pulse->follow({.devices = true, .streams = false});
    (void)f.finish(f.pulse->send(Request::set_volume(Target::sink("speakers"), 30.0)));
    CHECK(f.last().changes.empty());
    f.become_ready();
    f.scheduler.run_until_idle();
    CHECK(f.last().changes.size() == 1);
}

TEST_CASE("a request waits at most the timeout for a server that never comes",
          "[services][audio]") {
    Fixture f;
    f.pulse->follow({.devices = true, .streams = false});
    (void)f.finish(f.pulse->send(Request::mute(Target::sink("speakers"), true)));
    f.scheduler.advance(Pulse::kRequestTimeout);
    CHECK(f.outcome() == "the audio server isn't available");
}

TEST_CASE("losing the server fails what is in flight", "[services][audio]") {
    Fixture f;
    f.pulse->follow({.devices = true, .streams = false});
    f.become_ready();
    (void)f.finish(f.pulse->send(Request::mute(Target::sink("speakers"), true)));
    f.last().events.state(pulse::State::Terminated);
    f.scheduler.run_until_idle();
    CHECK(f.outcome() == "lost the audio server");
}

TEST_CASE("a request while nothing is followed is refused", "[services][audio]") {
    Fixture f;
    CHECK(f.finish(f.pulse->send(Request::mute(Target::sink("speakers"), true))) ==
          "the audio server isn't followed");
}

TEST_CASE("defaults and moves reach the connection by name", "[services][audio]") {
    Fixture f;
    f.pulse->follow({.devices = true, .streams = true});
    f.become_ready();
    (void)f.finish(f.pulse->send(Request::make_default(Target::sink("headphones"))));
    (void)f.finish(f.pulse->send(Request::move(Target::stream(30), "headphones")));
    (void)f.finish(f.pulse->send(Request::mute(Target::recording(40), true)));
    CHECK(f.last().log.size() >= 3);
    CHECK(f.last().changes[0].what == "make_default sink headphones");
    CHECK(f.last().changes[1].what == "move sink input 30 headphones");
    CHECK(f.last().changes[2].what == "set_mute source output 40 on");
}

// With a server of the developer's own: `LUNEBAR_TEST_PULSE=1 services_test "[pulse]"`. Only reads.
TEST_CASE("the running audio server fills the snapshot", "[services][audio][pulse]") {
    if (std::getenv("LUNEBAR_TEST_PULSE") == nullptr) {
        SKIP("needs an audio server; set LUNEBAR_TEST_PULSE=1");
    }
    platform::GlibScheduler scheduler;
    const auto pulse = Pulse::make(scheduler, [](Pulse::Connection::Events events) {
        return Pulse::Connection::open(std::move(events));
    });
    pulse->follow({.devices = true, .streams = true});
    const auto context = Glib::MainContext::get_default();
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (pulse->snapshot().sinks.empty() && std::chrono::steady_clock::now() < deadline) {
        context->iteration(false);
        std::this_thread::sleep_for(1ms);
    }
    const auto snapshot = pulse->snapshot();
    CHECK(snapshot.available);
    REQUIRE_FALSE(snapshot.sinks.empty());
    CHECK(snapshot.default_sink);
    CHECK_FALSE(snapshot.sinks.front().name.empty());
    pulse->follow({});
    for (auto end = std::chrono::steady_clock::now() + 50ms;
         std::chrono::steady_clock::now() < end;) {
        context->iteration(false);
    }
}
